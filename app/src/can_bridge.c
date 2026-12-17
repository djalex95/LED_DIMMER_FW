/**
 * @file can_bridge.c
 * @brief NMEA 2000 message handling of the application (see can_bridge.h).
 *
 * Private PGN 61184, common header (8 bytes):
 * byte 0..1 vendor word (manufacturer | 0x1800 | industry << 13), byte 2 schema,
 * byte 3 operation (bit 7 set = reply), byte 4 channel, bytes 5..7 operation data.
 * Schema 1 operations: 1 reset fault, 2 configure (low-light %; byte 7 ignored), 3 query.
 * Reply: byte 6 = dimmer_result, byte 7 = fault bits of the channel.
 */
#include "can_bridge.h"
#include <string.h>
/* Public API: see can_bridge.h. */
bool can_bridge_output(void *ctx,uint8_t ch,bool on,uint8_t duty) {
    can_bridge *b=ctx;
    if(ch>=DIMMER_CHANNELS || duty>100)return false;
    /* Zero duty is OFF and preserves the last nonzero level. */
    dimmer_command c={0}; c.kind=DIMMER_CMD_SET;c.channel=ch;
    c.on=on && duty!=0;c.brightness=(uint16_t)(duty*100u);
    /* A percent that only repeats the rounded current value (e.g. PGN 127502 switching)
       must not replace the finer 0.01 % level: keep LAST (or the applied level) instead. */
    dimmer_channel state[DIMMER_CHANNELS];b->state(b->context,state);
    uint16_t current=state[ch].on ? state[ch].level : state[ch].brightness;
    if(duty!=0 && (uint8_t)((current+50u)/100u)==duty) {
        if(on && state[ch].on)return true; /* already applied: nothing to change */
        c.brightness=c.on ? current : 0u; /* OFF with brightness 0 keeps LAST */
    }
    return b->execute(b->context,&c)==DIMMER_OK;
}
void can_bridge_publish(can_bridge *b) {
    if(b->output_config) {
        output_config oc;b->output_config(b->context,&oc);
        uint32_t dimmable=((1u<<DIMMER_CHANNELS)-1u)&~(uint32_t)oc.on_off;
        if(b->node->identity.dimmable_mask!=dimmable) {
            b->node->identity.dimmable_mask=dimmable;
            b->node->reports_pending|=(1u<<DIMMER_CHANNELS)-1u;b->node->switch_pending=true;
        }
    }
    dimmer_channel state[DIMMER_CHANNELS];b->state(b->context,state);
    for(uint8_t i=0;i<DIMMER_CHANNELS;i++) {
        /* A non-dimmable (on/off) channel always reports 100 %, also while OFF: the library
           keeps this duty for a command with state only (Cerbo switch), and a non-dimmable
           channel accepts nothing but 100. LAST stays in the dimmer for a return to dimming. */
        uint8_t duty=(uint8_t)(((state[i].on ? state[i].level : state[i].brightness)+50u)/100u);
        if(!(b->node->identity.dimmable_mask&(1u<<i))) duty=100;
        (void)n2k_observe_output(b->node,i,state[i].on,duty);
        (void)n2k_observe_fault(b->node,i,state[i].faults!=0u); /* 127501: Error while latched */
    }
}
/* Public API: see can_bridge.h. */
void can_bridge_measure(can_bridge *b,uint32_t now) {
    if(!b->measure || !b->measure_ms || b->node->state!=N2K_READY) {b->measure_started=false;return;}
    uint32_t step=b->measure_ms/DIMMER_CHANNELS;
    if(b->measure_started && (uint32_t)(now-b->measure_at)<step)return;
    uint8_t ch=(uint8_t)(b->measure_next%DIMMER_CHANNELS);
    uint16_t ma=0xFFFFu,cv=0xFFFFu;b->measure(b->context,ch,&ma,&cv);
    if(!n2k_send_measurement(b->node,ch,ma,cv))return; /* queue full: retry next call */
    b->measure_at=now;b->measure_started=true;b->measure_next=(uint8_t)((ch+1u)%DIMMER_CHANNELS);
}
/** @brief Stores a 32-bit value little endian. */
static void put32(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(8*i));}
/* Public API: see can_bridge.h. INFO (op 1) gets the 26-byte reply (mode APP, bootloader
   present, versions, image length, block size 128); ENTER (op 2, "UPD") is accepted only
   with a bootloader; all other operations are NOT_SUPPORTED (transfer is bootloader-only). */
size_t can_bridge_update(const can_boot_info *boot,const uint8_t *req,size_t len,uint8_t reply[26],bool *enter) {
    *enter=false;
    if(len<8 || req[2]!=BOOT_SCHEMA || (req[3]&BOOT_REPLY))return 0;
    uint8_t op=req[3];
    memcpy(reply,req,5);reply[3]=(uint8_t)(op|BOOT_REPLY);
    if(op==BOOT_OP_INFO && len==8) {
        memset(reply+5,0,21);
        reply[5]=(uint8_t)BOOT_RES_OK;reply[6]=(uint8_t)BOOT_MODE_APP;reply[7]=(uint8_t)(BOOT_HW_FLAGS | (boot->boot_present ? 1u : 0u));
        put32(reply+8,boot->boot_present ? boot->boot_version : 0u);
        put32(reply+12,boot->app_version);put32(reply+16,boot->app_length);
        put32(reply+20,0xFFFFFFFFu);reply[24]=128;reply[25]=0;
        return 26;
    }
    boot_res r=BOOT_RES_NOT_SUPPORTED;
    if(op==BOOT_OP_ENTER && len==8) {
        if(memcmp(req+5,"UPD",3))r=BOOT_RES_INVALID;
        else if(boot->boot_present){r=BOOT_RES_OK;*enter=true;}
    }
    reply[5]=(uint8_t)r;reply[6]=(uint8_t)BOOT_MODE_APP;reply[7]=0xFF;
    return 8;
}
/**
 * @brief Answers update schema 2 requests while the application runs (can_bridge_update()).
 * @param b Bridge.
 * @param m Request (vendor and address already checked).
 */
static void update_message(can_bridge *b,const n2k_message *m) {
    n2k_message reply=*m;reply.dst=m->src;reply.priority=6;
    bool enter=false;
    /* INFO and ENTER are single-frame requests: a fast packet one is answered NOT_SUPPORTED. */
    size_t n=can_bridge_update(&b->boot,m->data,m->pgn==BOOT_PGN_CONTROL ? m->len : 0u,reply.data,&enter);
    if(!n){memcpy(reply.data,m->data,5);reply.data[3]=(uint8_t)(m->data[3]|BOOT_REPLY);reply.data[5]=(uint8_t)BOOT_RES_NOT_SUPPORTED;reply.data[6]=(uint8_t)BOOT_MODE_APP;reply.data[7]=0xFF;n=8;}
    reply.pgn=n==26 ? BOOT_PGN_DATA : BOOT_PGN_CONTROL;reply.len=(uint16_t)n;
    if(enter)b->enter_update=true;
    (void)n2k_send(b->node,&reply);
}
static uint16_t get16(const uint8_t *p){return (uint16_t)(p[0]|(uint16_t)p[1]<<8);}
static void put16(uint8_t *p,uint16_t v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);}
/**
 * @brief Schema 1 ops 4..11 on PGN 126720: channel configuration, hardware trip current,
 * channel names and start option. Same records and limits as the BLE operations.
 * Reply on 126720: header, op|0x80, channel, token, result, then
 * ops 4/5 (valid channel): flags, low-light u16, trip u16, hardware trip u16;
 * ops 6/7: hardware trip u16; ops 8/9 (valid channel): name (0..10 bytes); ops 10/11: start option u8.
 * The data always show the state after the request, also after a refusal.
 */
static void config_message(can_bridge *b,const n2k_message *m) {
    uint8_t op=m->data[3],ch=m->data[4];const uint8_t *a=m->data+6;
    if(op<CAN_OP_GET_CONFIG || op>CAN_OP_SET_START)return;
    output_config oc;b->output_config(b->context,&oc);
    dimmer_result r=DIMMER_INVALID;
    bool channel_op=op<=CAN_OP_SET_CONFIG || op==CAN_OP_GET_NAME || op==CAN_OP_SET_NAME,valid_ch=ch<DIMMER_CHANNELS;
    if(op==CAN_OP_GET_CONFIG || op==CAN_OP_GET_HW_TRIP || op==CAN_OP_GET_NAME || op==CAN_OP_GET_START) {
        if(m->len==6 && (!channel_op || valid_ch))r=DIMMER_OK;
    } else if(op==CAN_OP_SET_CONFIG && valid_ch && m->len==11) {
        uint16_t low=get16(a+1),trip=get16(a+3);
        if(!(a[0]&~(CAN_CFG_ENABLED|CAN_CFG_LINEAR|CAN_CFG_ON_OFF)) &&
           (low==0xFFFFu || (low>=DIMMER_MIN_LIGHT && low<=DIMMER_FULL_SCALE)) && output_config_trip_valid(trip)) {
            dimmer_command c={0};c.kind=DIMMER_CMD_OUTPUT;c.channel=ch;c.on=(a[0]&CAN_CFG_ENABLED)!=0u;
            c.linear=(a[0]&CAN_CFG_LINEAR)!=0u;c.on_off=(a[0]&CAN_CFG_ON_OFF)!=0u;c.trip_ma=trip;
            r=b->execute(b->context,&c);
            /* 0xffff leaves the shared level untouched when GX edits a channel. */
            if(r==DIMMER_OK && low!=0xFFFFu) {
                dimmer_command k={0};k.kind=DIMMER_CMD_CONFIGURE;k.channel=ch;k.low_light=low;r=b->execute(b->context,&k);
            }
        }
    } else if(op==CAN_OP_SET_NAME && valid_ch && m->len>=6 && m->len<=6u+OUTPUT_NAME_MAX) {
        unsigned n=m->len-6u;
        if(output_config_name_valid((const char *)a,n)) {
            dimmer_command c={0};c.kind=DIMMER_CMD_NAME;c.channel=ch;c.name_length=(uint8_t)n;memcpy(c.name,a,n);
            r=b->execute(b->context,&c);
        }
    } else if(op==CAN_OP_SET_START && m->len==7 && a[0]<=1u) {
        dimmer_command c={0};c.kind=DIMMER_CMD_START;c.start_off=a[0]!=0u;r=b->execute(b->context,&c);
    } /* CAN_OP_SET_HW_TRIP: always INVALID */
    b->output_config(b->context,&oc);
    n2k_message reply={0};reply.pgn=m->pgn;reply.priority=6;reply.dst=m->src;
    memcpy(reply.data,m->data,6);reply.data[3]=(uint8_t)(op|0x80u);reply.data[6]=(uint8_t)r;reply.len=7;
    if(op<=CAN_OP_SET_CONFIG && valid_ch) {
        dimmer_channel state[DIMMER_CHANNELS];b->state(b->context,state);
        reply.data[7]=(uint8_t)((((oc.enabled>>ch)&1u) ? CAN_CFG_ENABLED : 0u) |
                                (((oc.linear>>ch)&1u) ? CAN_CFG_LINEAR : 0u) | (((oc.on_off>>ch)&1u) ? CAN_CFG_ON_OFF : 0u));
        put16(reply.data+8,state[ch].low_light);put16(reply.data+10,oc.trip_ma[ch]);put16(reply.data+12,output_config_hw_trip(&oc));reply.len=14;
    } else if(op==CAN_OP_GET_HW_TRIP || op==CAN_OP_SET_HW_TRIP) {put16(reply.data+7,output_config_hw_trip(&oc));reply.len=9;}
    else if((op==CAN_OP_GET_NAME || op==CAN_OP_SET_NAME) && valid_ch) {
        size_t n=strlen(oc.names[ch]);memcpy(reply.data+7,oc.names[ch],n);reply.len=(uint16_t)(7u+n);
    } else if(op==CAN_OP_GET_START || op==CAN_OP_SET_START) {reply.data[7]=oc.start_off ? 1u : 0u;reply.len=8;}
    (void)n2k_send(b->node,&reply);
}
/* Filters: node ready, PGN 61184/126720, addressed to us, valid source, own vendor word, no reply bit. */
void can_bridge_message(void *ctx,const n2k_message *m) {
    can_bridge *b=ctx;n2k_node *n=b->node;
    if(n->state!=N2K_READY || (m->pgn!=BOOT_PGN_CONTROL && m->pgn!=BOOT_PGN_DATA) ||
       m->dst!=n->address || m->src>N2K_MAX_ADDRESS || m->len<6)return;
    uint16_t vendor=(uint16_t)(n->identity.manufacturer|0x1800u|((uint16_t)n->identity.industry<<13));
    if(m->data[0]!=(uint8_t)vendor || m->data[1]!=(uint8_t)(vendor>>8) || (m->data[3]&0x80u))return;
    if(m->data[2]==BOOT_SCHEMA){if(m->len>=8)update_message(b,m);return;}
    if(m->data[2]==1 && m->pgn==BOOT_PGN_DATA) {if(b->output_config && m->len>=6)config_message(b,m);return;}
    if(m->data[2]!=1 || m->pgn!=BOOT_PGN_CONTROL || m->len!=8)return;
    uint8_t op=m->data[3],ch=m->data[4];
    dimmer_command c={0};c.channel=ch;dimmer_result r=DIMMER_INVALID;
    if(ch<DIMMER_CHANNELS) {
        if(op==1 && m->data[6]==0 && m->data[7]==0) {
            c.kind=DIMMER_CMD_RESET_FAULT;r=b->execute(b->context,&c);
        } else if(op==2 && m->data[6]>=1 && m->data[6]<=100 && m->data[7]<=1) {
            /* data[7] was the start option MAX; it is accepted and ignored (START is global now). */
            c.kind=DIMMER_CMD_CONFIGURE;c.low_light=(uint16_t)(m->data[6]*100u);r=b->execute(b->context,&c);
        } else if(op==3 && m->data[6]==0 && m->data[7]==0)r=DIMMER_OK;
    }
    dimmer_channel state[DIMMER_CHANNELS];b->state(b->context,state);
    n2k_message reply=*m;reply.dst=m->src;reply.priority=6;reply.data[3]=(uint8_t)(op|0x80u);
    reply.data[6]=(uint8_t)r;reply.data[7]=ch<DIMMER_CHANNELS ? (uint8_t)state[ch].faults : 255;
    (void)n2k_send(n,&reply);
}
