/**
 * @file ble_proto.c
 * @brief App protocol on the BLE data channel (see ble_proto.h, docs/BLE_APP_PROTOCOL.md).
 */
#include "ble_proto.h"
#include "device_id.h"
#include "output_config.h"
#include "ble_security.h"
#include "factory_reset.h"
#include <string.h>

/* Little-endian helpers. */
static void put16(uint8_t *p, uint16_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }
static void put32(uint8_t *p, uint32_t v) { for(unsigned i=0;i<4u;i++) p[i]=(uint8_t)(v>>(8u*i)); }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0]|(uint16_t)p[1]<<8); }

/**
 * @brief Encodes the record of channel @p ch: channel, flags, level, LAST, low-light, faults, mean and peak current.
 * @param with_current false: current field and CURRENT_VALID flag are left out (change detection).
 */
static void channel_record(ble_proto *p, const dimmer_channel *s, unsigned ch, uint32_t released, bool with_current, uint8_t *out) {
    output_config oc; p->ops.output_config(p->ops.context,&oc);
    uint32_t enabled=oc.enabled;
    uint16_t mean=BLE_CURRENT_UNKNOWN, peak=BLE_CURRENT_UNKNOWN;
    bool valid=with_current && p->ops.current(p->ops.context,ch,&mean,&peak);
    if(!valid) { mean=BLE_CURRENT_UNKNOWN; peak=BLE_CURRENT_UNKNOWN; }
    uint8_t flags=(uint8_t)((s->on ? BLE_CH_ON : 0u) |
        (s->restore_pending ? BLE_CH_RESTORE_PENDING : 0u) | (((released>>ch)&1u) ? BLE_CH_RELEASED : 0u) |
        (((enabled>>ch)&1u) ? BLE_CH_ENABLED : 0u) | (valid ? BLE_CH_CURRENT_VALID : 0u));
    out[0]=(uint8_t)ch; out[1]=flags;
    put16(out+2,s->on ? s->level : 0u); put16(out+4,s->brightness); put16(out+6,s->low_light);
    out[8]=(uint8_t)(s->faults>0xFFu ? 0xFFu : s->faults);
    put16(out+9,mean); put16(out+11,peak);
}
/** @brief Encodes the configuration record of channel @p ch: channel, flags, low-light, trip current. */
static void config_record(ble_proto *p, const dimmer_channel *s, unsigned ch, uint8_t *out) {
    output_config oc; p->ops.output_config(p->ops.context,&oc);
    out[0]=(uint8_t)ch;
    out[1]=(uint8_t)((((oc.enabled>>ch)&1u) ? BLE_CFG_ENABLED : 0u) |
                     (((oc.linear>>ch)&1u) ? BLE_CFG_LINEAR : 0u) | (((oc.on_off>>ch)&1u) ? BLE_CFG_ON_OFF : 0u));
    put16(out+2,s->low_light); put16(out+4,oc.trip_ma[ch]);
}
static void put64(uint8_t *p, uint64_t v) { for(unsigned i=0;i<8u;i++) p[i]=(uint8_t)(v>>(8u*i)); }
/** @brief Encodes the device status record; @p with_uptime false zeroes uptime and voltages (change detection). */
static void status_record(ble_proto *p, const dimmer_channel s[DIMMER_CHANNELS], bool with_uptime, uint8_t *out) {
    ble_device_status st; memset(&st,0,sizeof st);
    p->ops.status(p->ops.context,&st);
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) if(s[i].faults) st.flags|=BLE_ST_FAULT;
    put16(out,st.flags); put32(out+2,with_uptime ? st.uptime_s : 0u);
    put16(out+6,with_uptime ? st.vin1_mv : 0u); put16(out+8,with_uptime ? st.vin2_mv : 0u);
    out[10]=st.storage; out[11]=st.n2k_address;
}
/** @brief Writes the response header and returns 3. */
static size_t header(uint8_t *r, uint8_t op, uint8_t seq, ble_status st) { r[0]=(uint8_t)(op|BLE_RESPONSE); r[1]=seq; r[2]=(uint8_t)st; return 3u; }
/** @brief Executes a command through the owner and maps the result. */
static ble_status run(ble_proto *p, const dimmer_command *c) {
    bool busy=false;
    dimmer_result r=p->ops.execute(p->ops.context,c,&busy);
    return busy ? BLE_BUSY : (ble_status)r;
}
/** @brief SET for one channel; level 0 with on = LAST. */
static ble_status set_channel(ble_proto *p, const dimmer_channel *s, unsigned ch, bool on, uint16_t level) {
    if(level>DIMMER_FULL_SCALE || (level!=0u && level<DIMMER_MIN_LIGHT)) return BLE_INVALID;
    dimmer_command c; memset(&c,0,sizeof c);
    c.kind=DIMMER_CMD_SET; c.channel=ch; c.on=on;
    c.brightness=on ? (level ? level : s->brightness) : 0u; /* OFF with 0 keeps LAST */
    ble_status st=run(p,&c);
    if(on && st==BLE_NOT_READY) { /* say why: channel disabled by the configuration */
        output_config oc; p->ops.output_config(p->ops.context,&oc);
        if(!((oc.enabled>>ch)&1u)) st=BLE_DISABLED;
    }
    return st;
}

/* Public API: see ble_proto.h. */
void ble_proto_init(ble_proto *p, const ble_proto_ops *ops, const ble_info *info) {
    memset(p,0,sizeof *p); p->ops=*ops; p->info=*info; p->live_next=DIMMER_CHANNELS;
}
void ble_proto_connected(ble_proto *p, uint32_t now) {
    dimmer_channel s[DIMMER_CHANNELS]; p->ops.state(p->ops.context,s);
    uint32_t released=p->ops.released(p->ops.context);
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) channel_record(p,&s[i],i,released,false,p->sent[i]);
    status_record(p,s,false,p->sent_status);
    p->live_ms=0; p->live_at=now; p->live_next=DIMMER_CHANNELS; p->event_counter=0;
}
size_t ble_proto_handle(ble_proto *p, const uint8_t *q, size_t n, uint8_t *r, size_t max, uint32_t now) {
    if(!q || !r || n<2u || max<3u || (q[0]&BLE_RESPONSE) || q[0]>=0x40u) return 0;
    uint8_t op=q[0], seq=q[1];
    const uint8_t *a=q+2; size_t args=n-2u;
    dimmer_channel s[DIMMER_CHANNELS]; p->ops.state(p->ops.context,s);
    uint32_t released=p->ops.released(p->ops.context);
    size_t len=header(r,op,seq,BLE_OK), need=3u;
    switch(op) {
    case BLE_OP_TRACE: {
        if (!p->ops.trace) return header(r,op,seq,BLE_NOT_SUPPORTED);
        size_t bytes=max-3u;
        ble_status st=p->ops.trace(a,args,r+3,&bytes);
        if (st!=BLE_OK) return header(r,op,seq,st);
        if (bytes>max-3u) break;
        return 3u+bytes;
    }
    case BLE_OP_GET_INFO:
        if(args) return header(r,op,seq,BLE_BAD_LENGTH);
        need+=16u; if(need>max) break;
        r[3]=BLE_PROTO_VERSION; put32(r+4,p->info.app_version); put32(r+8,p->info.boot_version);
        put32(r+12,p->info.serial); r[16]=DIMMER_CHANNELS; put16(r+17,p->info.capabilities);
        return need;
    case BLE_OP_GET_STATUS:
        if(args) return header(r,op,seq,BLE_BAD_LENGTH);
        need+=BLE_STATUS_RECORD; if(need>max) break;
        status_record(p,s,true,r+3); return need;
    case BLE_OP_GET_CHANNEL:
        if(args!=1u) return header(r,op,seq,BLE_BAD_LENGTH);
        if(a[0]>=DIMMER_CHANNELS) return header(r,op,seq,BLE_INVALID);
        need+=BLE_CHANNEL_RECORD; if(need>max) break;
        channel_record(p,&s[a[0]],a[0],released,true,r+3); return need;
    case BLE_OP_GET_CHANNELS:
        if(args) return header(r,op,seq,BLE_BAD_LENGTH);
        need+=DIMMER_CHANNELS*BLE_CHANNEL_RECORD; if(need>max) break;
        for(unsigned i=0;i<DIMMER_CHANNELS;i++) channel_record(p,&s[i],i,released,true,r+3+i*BLE_CHANNEL_RECORD);
        return need;
    case BLE_OP_SUBSCRIBE: {
        if(args!=2u) return header(r,op,seq,BLE_BAD_LENGTH);
        uint16_t ms=get16(a);
        if(ms && (ms<BLE_LIVE_MIN_MS || ms>BLE_LIVE_MAX_MS)) return header(r,op,seq,BLE_INVALID);
        p->live_ms=ms; p->live_at=now; p->live_next=ms ? 0u : DIMMER_CHANNELS; /* first round at once */
        return len;
    }
    case BLE_OP_SET_CHANNEL: {
        if(args!=4u) return header(r,op,seq,BLE_BAD_LENGTH);
        if(a[0]>=DIMMER_CHANNELS || a[1]>1u) return header(r,op,seq,BLE_INVALID);
        ble_status st=set_channel(p,&s[a[0]],a[0],a[1]!=0u,get16(a+2));
        p->ops.state(p->ops.context,s); /* state after execution */
        len=header(r,op,seq,st);
        if(len+BLE_CHANNEL_RECORD<=max) { channel_record(p,&s[a[0]],a[0],released,true,r+3); len+=BLE_CHANNEL_RECORD; }
        return len;
    }
    case BLE_OP_SET_ALL: {
        if(args!=3u) return header(r,op,seq,BLE_BAD_LENGTH);
        if(a[0]>1u) return header(r,op,seq,BLE_INVALID);
        ble_status first=BLE_OK; uint8_t failed=0;
        for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
            ble_status st=set_channel(p,&s[i],i,a[0]!=0u,get16(a+1));
            if(st!=BLE_OK) { failed|=(uint8_t)(1u<<i); if(first==BLE_OK) first=st; }
        }
        len=header(r,op,seq,first); r[3]=failed; return len+1u;
    }
    case BLE_OP_RESET_FAULT: {
        if(args!=1u) return header(r,op,seq,BLE_BAD_LENGTH);
        if(a[0]>=DIMMER_CHANNELS) return header(r,op,seq,BLE_INVALID);
        dimmer_command c; memset(&c,0,sizeof c); c.kind=DIMMER_CMD_RESET_FAULT; c.channel=a[0];
        return header(r,op,seq,run(p,&c));
    }
    case BLE_OP_GET_CONFIG:
        if(args!=1u) return header(r,op,seq,BLE_BAD_LENGTH);
        if(a[0]>=DIMMER_CHANNELS) return header(r,op,seq,BLE_INVALID);
        need+=BLE_CONFIG_RECORD; if(need>max) break;
        config_record(p,&s[a[0]],a[0],r+3); return need;
    case BLE_OP_SET_CONFIG: {
        if(args!=6u) return header(r,op,seq,BLE_BAD_LENGTH);
        uint16_t low=get16(a+2), trip=get16(a+4);
        output_config oc; p->ops.output_config(p->ops.context,&oc);
        if(a[0]>=DIMMER_CHANNELS || (a[1]&~(BLE_CFG_ENABLED|BLE_CFG_LINEAR|BLE_CFG_ON_OFF)) || low<DIMMER_MIN_LIGHT || low>DIMMER_FULL_SCALE ||
           !output_config_trip_valid(trip)) return header(r,op,seq,BLE_INVALID);
        ble_status st=p->ops.set_config(p->ops.context,a[0],(a[1]&BLE_CFG_ENABLED)!=0u,
                                        (a[1]&BLE_CFG_LINEAR)!=0u,(a[1]&BLE_CFG_ON_OFF)!=0u,low,trip);
        p->ops.state(p->ops.context,s);
        len=header(r,op,seq,st);
        if(len+BLE_CONFIG_RECORD<=max) { config_record(p,&s[a[0]],a[0],r+3); len+=BLE_CONFIG_RECORD; }
        return len;
    }
    case BLE_OP_GET_NAME: {
        if(args) return header(r,op,seq,BLE_BAD_LENGTH);
        char name[DEVICE_NAME_MAX+1u];
        if(!p->ops.get_name(p->ops.context,name)) return header(r,op,seq,BLE_NOT_READY);
        size_t len_name=strlen(name);
        need+=len_name; if(need>max) break;
        memcpy(r+3,name,len_name); return need;
    }
    case BLE_OP_SET_NAME:
        if(!args || args>DEVICE_NAME_MAX) return header(r,op,seq,BLE_BAD_LENGTH);
        if(!device_name_valid((const char *)a,(unsigned)args)) return header(r,op,seq,BLE_INVALID);
        return header(r,op,seq,p->ops.set_name(p->ops.context,(const char *)a,(unsigned)args));
    case BLE_OP_GET_N2K: {
        if(args) return header(r,op,seq,BLE_BAD_LENGTH);
        ble_n2k_info info; memset(&info,0,sizeof info);
        if(!p->ops.get_n2k(p->ops.context,&info)) return header(r,op,seq,BLE_NOT_READY);
        need+=BLE_N2K_RECORD; if(need>max) break;
        r[3]=info.address; r[4]=info.preferred; r[5]=info.device_instance; r[6]=info.system_instance; r[7]=info.state;
        put64(r+8,info.name); put16(r+16,info.manufacturer); put32(r+18,info.unique_number);
        return need;
    }
    case BLE_OP_SET_N2K:
        if(args!=3u) return header(r,op,seq,BLE_BAD_LENGTH);
        if(a[0]>251u || a[2]>15u) return header(r,op,seq,BLE_INVALID);
        return header(r,op,seq,p->ops.set_n2k(p->ops.context,a[0],a[1],a[2]));
    case BLE_OP_SET_PIN:
        if(args!=6u) return header(r,op,seq,BLE_BAD_LENGTH);
        if(!ble_security_pin_valid((const char *)a,6u)) return header(r,op,seq,BLE_INVALID);
        if(!p->ops.set_pin) return header(r,op,seq,BLE_NOT_SUPPORTED);
        return header(r,op,seq,p->ops.set_pin(p->ops.context,(const char *)a));
    case BLE_OP_FACTORY_RESET:
        if(args!=4u) return header(r,op,seq,BLE_BAD_LENGTH);
        if(a[0]<FACTORY_SETTINGS || a[0]>FACTORY_ALL || a[1]!='R' || a[2]!='S' || a[3]!='T') return header(r,op,seq,BLE_INVALID);
        if(!p->ops.factory_reset) return header(r,op,seq,BLE_NOT_SUPPORTED);
        return header(r,op,seq,p->ops.factory_reset(p->ops.context,a[0]));
    case BLE_OP_GET_SECURITY: {
        if(args) return header(r,op,seq,BLE_BAD_LENGTH);
        if(!p->ops.security) return header(r,op,seq,BLE_NOT_SUPPORTED);
        need+=BLE_SECURITY_RECORD; if(need>max) break;
        uint8_t sf=0, bonds=0xFFu; bool def=false;
        p->ops.security(p->ops.context,&sf,&bonds,&def);
        r[3]=sf; r[4]=bonds; r[5]=def ? BLE_SEC_DEFAULT_PIN : 0u; return need;
    }
    case BLE_OP_GET_PWM: {
        if(args) return header(r,op,seq,BLE_BAD_LENGTH);
        output_config oc; p->ops.output_config(p->ops.context,&oc);
        need+=2u; if(need>max) break;
        put16(r+3,oc.pwm_hz); return need;
    }
    case BLE_OP_SET_PWM: {
        if(args!=2u) return header(r,op,seq,BLE_BAD_LENGTH);
        uint16_t hz=get16(a);
        if(!pwm_hz_valid(hz)) return header(r,op,seq,BLE_INVALID);
        dimmer_command c; memset(&c,0,sizeof c); c.kind=DIMMER_CMD_PWM; c.pwm_hz=hz;
        return header(r,op,seq,run(p,&c));
    }
    case BLE_OP_GET_HW_TRIP: {
        if(args) return header(r,op,seq,BLE_BAD_LENGTH);
        output_config oc; p->ops.output_config(p->ops.context,&oc);
        need+=2u; if(need>max) break;
        put16(r+3,output_config_hw_trip(&oc)); return need;
    }
    case BLE_OP_SET_HW_TRIP:
        return header(r,op,seq,BLE_NOT_SUPPORTED); /* follows the channel trip currents */
    case BLE_OP_GET_START: {
        if(args) return header(r,op,seq,BLE_BAD_LENGTH);
        output_config oc; p->ops.output_config(p->ops.context,&oc);
        need+=1u; if(need>max) break;
        r[3]=oc.start_off ? 1u : 0u; return need;
    }
    case BLE_OP_SET_START: {
        if(args!=1u) return header(r,op,seq,BLE_BAD_LENGTH);
        if(a[0]>1u) return header(r,op,seq,BLE_INVALID);
        dimmer_command c; memset(&c,0,sizeof c); c.kind=DIMMER_CMD_START; c.start_off=a[0]!=0u;
        return header(r,op,seq,run(p,&c));
    }
    case BLE_OP_GET_CH_NAME: {
        if(args!=1u) return header(r,op,seq,BLE_BAD_LENGTH);
        if(a[0]>=DIMMER_CHANNELS) return header(r,op,seq,BLE_INVALID);
        output_config oc; p->ops.output_config(p->ops.context,&oc);
        size_t name_len=strlen(oc.names[a[0]]);
        need+=1u+name_len; if(need>max) break;
        r[3]=a[0]; memcpy(r+4,oc.names[a[0]],name_len); return need;
    }
    case BLE_OP_SET_CH_NAME: {
        if(!args || args>1u+OUTPUT_NAME_MAX) return header(r,op,seq,BLE_BAD_LENGTH);
        if(a[0]>=DIMMER_CHANNELS || !output_config_name_valid((const char *)a+1,(unsigned)(args-1u))) return header(r,op,seq,BLE_INVALID);
        dimmer_command c; memset(&c,0,sizeof c); c.kind=DIMMER_CMD_NAME; c.channel=a[0];
        c.name_length=(uint8_t)(args-1u); memcpy(c.name,a+1,args-1u);
        return header(r,op,seq,run(p,&c));
    }
    case BLE_OP_UPDATE: {
        if(args<8u) return header(r,op,seq,BLE_BAD_LENGTH);
        size_t reply_len=0;
        uint8_t reply[32];
        ble_status st=p->ops.update(p->ops.context,a,args,reply,sizeof reply,&reply_len);
        if(st!=BLE_OK) return header(r,op,seq,st);
        need+=reply_len; if(need>max) break;
        memcpy(r+3,reply,reply_len); return need;
    }
    case BLE_OP_UNLOCK:
        if(args!=1u) return header(r,op,seq,BLE_BAD_LENGTH);
        if(a[0]>=DIMMER_CHANNELS) return header(r,op,seq,BLE_INVALID);
        return header(r,op,seq,p->ops.unlock(p->ops.context,a[0]));
    default:
        return header(r,op,seq,BLE_UNKNOWN_OP);
    }
    return header(r,op,seq,BLE_TOO_LONG);
}
size_t ble_proto_poll_event(ble_proto *p, uint8_t *out, size_t max, uint32_t now) {
    if(!out || max<2u+BLE_CHANNEL_RECORD) return 0;
    dimmer_channel s[DIMMER_CHANNELS]; p->ops.state(p->ops.context,s);
    uint32_t released=p->ops.released(p->ops.context);
    /* 1. State changes (without current, so measurement noise never floods the link). */
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
        uint8_t rec[BLE_CHANNEL_RECORD];
        channel_record(p,&s[i],i,released,false,rec);
        if(memcmp(rec,p->sent[i],sizeof rec)) {
            memcpy(p->sent[i],rec,sizeof rec);
            out[0]=BLE_EVT_CHANNEL; out[1]=p->event_counter++;
            channel_record(p,&s[i],i,released,true,out+2);
            return 2u+BLE_CHANNEL_RECORD;
        }
    }
    uint8_t st[BLE_STATUS_RECORD];
    status_record(p,s,false,st);
    if(memcmp(st,p->sent_status,sizeof st)) {
        memcpy(p->sent_status,st,sizeof st);
        out[0]=BLE_EVT_STATUS; out[1]=p->event_counter++;
        status_record(p,s,true,out+2);
        return 2u+BLE_STATUS_RECORD;
    }
    /* 2. Periodic live events: one round of all channels per interval. */
    if(!p->live_ms) return 0;
    if(p->live_next>=DIMMER_CHANNELS) {
        if((uint32_t)(now-p->live_at)<p->live_ms) return 0;
        p->live_at=now; p->live_next=0;
    }
    unsigned i=p->live_next++;
    out[0]=BLE_EVT_CHANNEL; out[1]=p->event_counter++;
    channel_record(p,&s[i],i,released,true,out+2);
    return 2u+BLE_CHANNEL_RECORD;
}
