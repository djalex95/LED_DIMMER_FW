/**
 * @file test_can_bridge.c
 * @brief Host test of can_bridge.c: Group Function load control (Cerbo), proprietary
 *        channel requests and the INFO/ENTER update requests, on the real n2k.c.
 */
#include "can_bridge.h"
#include <assert.h>
#include <string.h>
static dimmer d;static n2k_node node;static can_bridge bridge;static output_config cfg;
static bool ready;static unsigned calls,sent,before_calls;static n2k_frame frames[256];
/** @brief Fake output driver: always succeeds. */
static dimmer_result apply(void *ctx,unsigned ch,bool on,uint16_t value) {
    (void)ctx;(void)ch;(void)value;return on && !ready ? DIMMER_NOT_READY : DIMMER_OK;
}
/** @brief Command executor as in dimmer_runtime.c, applied to the local dimmer. */
static dimmer_result execute(void *ctx,const dimmer_command *c) {
    (void)ctx;calls++;
    if(c->kind==DIMMER_CMD_SET)return dimmer_set(&d,c->channel,c->on,c->brightness,400);
    if(c->kind==DIMMER_CMD_CONFIGURE)return dimmer_configure(&d,c->channel,c->low_light,400);
    if(c->kind==DIMMER_CMD_RESET_FAULT)return dimmer_reset_fault(&d,c->channel);
    if(c->kind==DIMMER_CMD_OUTPUT) { /* as dimmer_runtime.c output_command() */
        if(!output_config_trip_valid(c->trip_ma))return DIMMER_INVALID;
        uint8_t bit=(uint8_t)(1u<<c->channel);
        cfg.enabled=c->on ? (uint8_t)(cfg.enabled|bit) : (uint8_t)(cfg.enabled&~bit);
        cfg.linear=c->linear ? (uint8_t)(cfg.linear|bit) : (uint8_t)(cfg.linear&~bit);
        cfg.on_off=c->on_off ? (uint8_t)(cfg.on_off|bit) : (uint8_t)(cfg.on_off&~bit);
        cfg.trip_ma[c->channel]=c->trip_ma;return dimmer_set_on_off(&d,c->channel,c->on_off,400);
    }
    if(c->kind==DIMMER_CMD_START){cfg.start_off=c->start_off;return DIMMER_OK;}
    if(c->kind==DIMMER_CMD_NAME) {
        if(!output_config_name_valid(c->name,c->name_length))return DIMMER_INVALID;
        memcpy(cfg.names[c->channel],c->name,c->name_length);cfg.names[c->channel][c->name_length]=0;return DIMMER_OK;
    }
    return DIMMER_INVALID;
}
/** @brief can_bridge::output_config: the local configuration. */
static void read_config(void *ctx,output_config *out) {(void)ctx;*out=cfg;}
/** @brief State callback: copies the local dimmer channels. */
static void state(void *ctx,dimmer_channel out[DIMMER_CHANNELS]) {(void)ctx;memcpy(out,d.channels,sizeof d.channels);}
/** @brief Records sent frames for inspection. */
static bool send_frame(void *ctx,const n2k_frame *f) {(void)ctx;assert(sent<256);frames[sent++]=*f;return true;}
/** @brief Fresh dimmer, node and bridge with a claimed address. */
static void init(void) {
    calls=sent=0;ready=false;dimmer_init(&d,apply,NULL);output_config_default(&cfg);
    n2k_identity i={0};i.channels=4;i.dimmable_mask=15;i.manufacturer=2042;i.industry=4;i.unique_number=1;
    n2k_settings s={0};s.address=40;bridge=(can_bridge){.node=&node,.execute=execute,.state=state};
    n2k_callbacks cb={&bridge,send_frame,can_bridge_output,can_bridge_message,NULL};
    assert(n2k_init(&node,&i,&s,&cb,0));n2k_poll(&node,0);n2k_poll(&node,251);assert(node.state==N2K_READY);
}
/** @brief Feeds a Group Function command (PGN 126208) for PGN 127500 with state @p on and duty @p duty. */
static void group(uint8_t on,uint8_t duty) {
    /* Actual Cerbo Group Function fast-packet, not a direct callback invocation. */
    uint8_t bytes[12]={1,0x0c,0xf2,1,0xf8,3,2,0,3,on,6,duty};
    n2k_frame a={0},b={0};a.id=b.id=n2k_can_id(N2K_PGN_GROUP,3,200,node.address);a.dlc=b.dlc=8;
    a.data[0]=0;a.data[1]=12;memcpy(a.data+2,bytes,6);
    b.data[0]=1;memcpy(b.data+1,bytes+6,6);b.data[7]=255;
    n2k_receive(&node,&a,300);n2k_receive(&node,&b,301);can_bridge_publish(&bridge);
}
/** @brief Group Function on 127500 with channel and state only (no duty), as the Cerbo sends it for a switch. */
static void group_state(uint8_t ch,uint8_t on) {
    uint8_t bytes[10]={1,0x0c,0xf2,1,0xf8,2,2,ch,3,on};
    n2k_frame a={0},b={0};a.id=b.id=n2k_can_id(N2K_PGN_GROUP,3,200,node.address);a.dlc=b.dlc=8;
    a.data[0]=0;a.data[1]=10;memcpy(a.data+2,bytes,6);
    memset(b.data,255,8);b.data[0]=1;memcpy(b.data+1,bytes+6,4);
    n2k_receive(&node,&a,300);n2k_receive(&node,&b,301);can_bridge_publish(&bridge);
}
/** @brief Builds a proprietary single-frame request (opcode, channel). */
static n2k_frame private_request(uint8_t op,uint8_t ch) {
    uint16_t vendor=(uint16_t)(2042u|0x1800u|(4u<<13));
    n2k_frame f={0};f.id=n2k_can_id(61184,6,200,40);f.dlc=8;
    f.data[0]=(uint8_t)vendor;f.data[1]=(uint8_t)(vendor>>8);f.data[2]=1;f.data[3]=op;f.data[4]=ch;f.data[5]=42;return f;
}
/** @brief Index of the last sent frame of @p pgn, or -1; copies its first frame. */
static int last_reply(uint32_t pgn,n2k_frame *first) {
    /* Index of the last frame to 200 with this PGN (fast packet: its first frame). */
    int found=-1;
    for(unsigned j=0;j<sent;j++){n2k_message m={0};n2k_decode_id(frames[j].id,&m);
        if(m.pgn==pgn && m.dst==200 && (pgn!=BOOT_PGN_DATA || (frames[j].data[0]&31)==0)){found=(int)j;*first=frames[j];}}
    return found;
}
/** @brief Fake measurement: CH2 invalid, the others 100 mA * (channel+1) at 12.34 V. */
static void measure(void *ctx,unsigned ch,uint16_t *ma,uint16_t *cv) {
    (void)ctx;*ma=ch==1u ? 0xFFFFu : (uint16_t)(100u*(ch+1u));*cv=1234;
}
/** @brief PGN 65280: one channel per quarter period, all channels once per period, nothing before the claim. */
static void measurements(void) {
    init();bridge.measure=measure;bridge.measure_ms=1000;
    unsigned got[4]={0},count=0;uint16_t ma[4]={0};
    for(uint32_t t=300;t<2300;t+=10) {
        unsigned from=sent;can_bridge_measure(&bridge,t);n2k_poll(&node,t);
        for(unsigned j=from;j<sent;j++){n2k_message m={0};n2k_decode_id(frames[j].id,&m);
            if(m.pgn!=65280)continue;
            uint8_t ch=frames[j].data[2];assert(ch<4 && frames[j].data[5]==(1234&255) && frames[j].data[6]==(1234>>8));
            got[ch]++;count++;ma[ch]=(uint16_t)(frames[j].data[3]|frames[j].data[4]<<8);}
    }
    assert(count==8);for(unsigned i=0;i<4;i++)assert(got[i]==2);
    assert(ma[0]==100 && ma[1]==0xFFFFu && ma[2]==300 && ma[3]==400); /* invalid stays unavailable, never 0 */
    n2k_restart_claim(&node);unsigned from=sent;can_bridge_measure(&bridge,2400);n2k_poll(&node,2400);
    for(unsigned j=from;j<sent;j++){n2k_message m={0};n2k_decode_id(frames[j].id,&m);assert(m.pgn!=65280);}
}
/** @brief INFO/ENTER of the update protocol in application mode. */
static void update_requests(void) {
    /* Schema 2 in the application: INFO and ENTER only. */
    init();bridge.boot=(can_boot_info){true,0x00010100u,0x00000200u,40000u};
    uint16_t vendor=(uint16_t)(2042u|0x1800u|(4u<<13));
    n2k_frame f={0};f.id=n2k_can_id(BOOT_PGN_CONTROL,6,200,40);f.dlc=8;memset(f.data,255,8);
    f.data[0]=(uint8_t)vendor;f.data[1]=(uint8_t)(vendor>>8);f.data[2]=BOOT_SCHEMA;f.data[3]=BOOT_OP_INFO;f.data[4]=9;
    n2k_receive(&node,&f,300);n2k_poll(&node,300);n2k_frame r;
    int at=last_reply(BOOT_PGN_DATA,&r);assert(at>=0 && r.data[1]==26);
    /* Fast-packet payload: frame0 bytes 2..7 = payload 0..5, frame1 = 6..12, frame2 = 13..19. */
    assert(r.data[2]==(uint8_t)vendor && r.data[4]==BOOT_SCHEMA && r.data[5]==(BOOT_OP_INFO|BOOT_REPLY) && r.data[6]==9);
    n2k_frame r1=frames[at+1],r2=frames[at+2];
    assert(r.data[7]==BOOT_RES_OK && r1.data[1]==BOOT_MODE_APP && r1.data[2]==5);
    assert(r1.data[3]==0x00 && r1.data[4]==0x01 && r1.data[5]==0x01 && r1.data[6]==0x00); /* boot 1.1.0 */
    assert(r1.data[7]==0x00 && r2.data[1]==0x02); /* app 0x200 */
    assert(!bridge.enter_update);
    f.data[3]=BOOT_OP_ENTER;memcpy(f.data+5,"XXX",3);n2k_receive(&node,&f,310);n2k_poll(&node,310);
    assert(last_reply(BOOT_PGN_CONTROL,&r)>=0 && r.data[3]==(BOOT_OP_ENTER|BOOT_REPLY) && r.data[5]==BOOT_RES_INVALID && !bridge.enter_update);
    memcpy(f.data+5,"UPD",3);n2k_receive(&node,&f,320);n2k_poll(&node,320);
    assert(last_reply(BOOT_PGN_CONTROL,&r)>=0 && r.data[5]==BOOT_RES_OK && r.data[6]==BOOT_MODE_APP && bridge.enter_update);
    /* Transfer operations are refused by the application, also as fast packet. */
    f.data[3]=BOOT_OP_FINISH;n2k_receive(&node,&f,330);n2k_poll(&node,330);
    assert(last_reply(BOOT_PGN_CONTROL,&r)>=0 && r.data[3]==(BOOT_OP_FINISH|BOOT_REPLY) && r.data[5]==BOOT_RES_NOT_SUPPORTED);
    n2k_frame a=f,b2=f;a.id=b2.id=n2k_can_id(BOOT_PGN_DATA,6,200,40);
    a.data[0]=0;a.data[1]=8;a.data[2]=(uint8_t)vendor;a.data[3]=(uint8_t)(vendor>>8);a.data[4]=BOOT_SCHEMA;a.data[5]=BOOT_OP_BEGIN;a.data[6]=3;a.data[7]=255;
    b2.data[0]=1;memset(b2.data+1,255,7);n2k_receive(&node,&a,340);n2k_receive(&node,&b2,341);n2k_poll(&node,341);
    assert(last_reply(BOOT_PGN_CONTROL,&r)>=0 && r.data[3]==(BOOT_OP_BEGIN|BOOT_REPLY) && r.data[4]==3 && r.data[5]==BOOT_RES_NOT_SUPPORTED);
    /* Standalone image without bootloader: ENTER refused, INFO says so. */
    init();f.data[3]=BOOT_OP_ENTER;n2k_receive(&node,&f,300);n2k_poll(&node,300);
    assert(last_reply(BOOT_PGN_CONTROL,&r)>=0 && r.data[5]==BOOT_RES_NOT_SUPPORTED && !bridge.enter_update);
    assert(calls==0);
}
/** @brief Sends a schema 1 request on PGN 126720 (fast packet) from address 200 and returns the reassembled reply. */
static size_t config_request(const uint8_t *args,size_t n,uint8_t op,uint8_t ch,uint8_t reply[32],uint32_t at) {
    uint16_t vendor=(uint16_t)(2042u|0x1800u|(4u<<13));
    uint8_t p[24]={(uint8_t)vendor,(uint8_t)(vendor>>8),1,op,ch,77};memcpy(p+6,args,n);n+=6;
    n2k_frame f={0};f.id=n2k_can_id(BOOT_PGN_DATA,6,200,40);f.dlc=8;memset(f.data,255,8);
    f.data[0]=0x20;f.data[1]=(uint8_t)n;memcpy(f.data+2,p,n<6 ? n : 6);n2k_receive(&node,&f,at);
    for(size_t o=6,k=1;o<n;o+=7,k++){memset(f.data,255,8);f.data[0]=(uint8_t)(0x20|k);memcpy(f.data+1,p+o,n-o<7 ? n-o : 7);n2k_receive(&node,&f,at);}
    unsigned first=sent;n2k_poll(&node,at);n2k_poll(&node,at+1);
    size_t len=0,got=0;
    for(unsigned j=first;j<sent;j++){n2k_message m={0};n2k_decode_id(frames[j].id,&m);
        if(m.pgn!=BOOT_PGN_DATA || m.dst!=200)continue;
        if((frames[j].data[0]&31)==0){len=frames[j].data[1];memcpy(reply,frames[j].data+2,6);got=6;}
        else{memcpy(reply+got,frames[j].data+1,7);got+=7;}}
    return got>=len ? len : 0;
}
/** @brief Schema 1 ops 4..7 on 126720: channel function, trip currents, hardware trip, dimmable mask. */
static void config_requests(void) {
    init();ready=true;bridge.output_config=read_config;uint8_t r[32];
    /* GET_CONFIG CH2: enabled, low-light 5 %, 5.0 A, hardware 6.0 A (5.0 + 1) */
    assert(config_request(NULL,0,4,1,r,300)==14 && r[3]==0x84 && r[4]==1 && r[5]==77 && r[6]==DIMMER_OK);
    assert(r[7]==CAN_CFG_ENABLED && (r[8]|r[9]<<8)==500 && (r[10]|r[11]<<8)==5000 && (r[12]|r[13]<<8)==6000);
    /* CH2 on at 40 %, then SET_CONFIG on/off, low-light 10 %, 3.0 A: output goes to 100 % at once */
    assert(dimmer_set(&d,1,true,4000,310)==DIMMER_OK);
    const uint8_t set[]={CAN_CFG_ENABLED|CAN_CFG_ON_OFF,0xE8,0x03,0xB8,0x0B};
    assert(config_request(set,5,5,1,r,320)==14 && r[6]==DIMMER_OK && r[7]==(CAN_CFG_ENABLED|CAN_CFG_ON_OFF));
    assert((r[8]|r[9]<<8)==1000 && (r[10]|r[11]<<8)==3000 && cfg.on_off==2u && d.channels[1].on_off);
    assert(d.channels[1].level==DIMMER_FULL_SCALE && d.channels[1].brightness==4000 && d.channels[1].low_light==1000);
    const uint8_t keep[]={CAN_CFG_ENABLED|CAN_CFG_ON_OFF,0xFF,0xFF,0xB8,0x0B};
    assert(config_request(keep,5,5,1,r,321)==14 && r[6]==DIMMER_OK);
    for(unsigned i=0;i<4;i++)assert(d.channels[i].low_light==1000);
    /* 127500/127501: the channel is announced as not dimmable */
    can_bridge_publish(&bridge);assert(node.identity.dimmable_mask==(15u&~2u) && node.duty[1]==100);
    /* Bug 14.12.2026: OFF on/off channel with LAST 40 % published duty 40, so a state-only ON
       (Cerbo switch) was refused (non-dimmable needs 100). It must report 100 and switch on. */
    assert(dimmer_set(&d,1,false,0,321)==DIMMER_OK);can_bridge_publish(&bridge);
    assert(!node.on[1] && node.duty[1]==100 && d.channels[1].brightness==4000);
    group_state(1,2);assert(d.channels[1].on && node.on[1] && d.channels[1].level==DIMMER_FULL_SCALE);
    group_state(1,0);assert(!d.channels[1].on && !node.on[1]);
    assert(dimmer_set(&d,1,true,4000,322)==DIMMER_OK && d.channels[1].level==DIMMER_FULL_SCALE);
    /* former start MAX bit, unknown flag, trip out of range, bad channel, bad length: INVALID, nothing changed */
    const uint8_t mx[]={CAN_CFG_ENABLED|2u,0xF4,0x01,0x88,0x13};assert(config_request(mx,5,5,1,r,325)==14 && r[6]==DIMMER_INVALID);
    const uint8_t fl[]={0x10,0xF4,0x01,0x88,0x13};assert(config_request(fl,5,5,1,r,340)==14 && r[6]==DIMMER_INVALID);
    const uint8_t big[]={CAN_CFG_ENABLED,0xF4,0x01,0x30,0x25};assert(config_request(big,5,5,1,r,345)==14 && r[6]==DIMMER_INVALID && cfg.trip_ma[1]==3000);
    assert(config_request(set,5,5,4,r,350)==7 && r[6]==DIMMER_INVALID);
    assert(config_request(set,4,5,1,r,360)==14 && r[6]==DIMMER_INVALID);
    /* hardware trip follows the channels: 5 A channel -> 6 A, 9.5 A rejected; SET refused */
    const uint8_t hi[]={CAN_CFG_ENABLED,0xF4,0x01,0x88,0x13};
    assert(config_request(hi,5,5,1,r,370)==14 && r[6]==DIMMER_OK && cfg.trip_ma[1]==5000 && !cfg.on_off && (r[12]|r[13]<<8)==6000);
    assert(config_request(NULL,0,6,0,r,375)==9 && r[3]==0x86 && r[6]==DIMMER_OK && (r[7]|r[8]<<8)==6000);
    const uint8_t max[]={CAN_CFG_ENABLED,0xF4,0x01,0x1C,0x25};
    assert(config_request(max,5,5,1,r,380)==14 && r[6]==DIMMER_INVALID && (r[12]|r[13]<<8)==6000);
    const uint8_t hw[]={0x1C,0x25};before_calls=calls;
    assert(config_request(hw,2,7,0,r,390)==9 && r[6]==DIMMER_INVALID && (r[7]|r[8]<<8)==6000 && calls==before_calls);
    /* back to dimming: the ON channel returns to LAST (40 %), dimmable again */
    assert(d.channels[1].level==4000 && !d.channels[1].on_off);
    can_bridge_publish(&bridge);assert(node.identity.dimmable_mask==15u && node.duty[1]==40);
    /* channel names: get (empty), set 10 bytes, too long, control character, bad channel, delete */
    assert(config_request(NULL,0,8,2,r,400)==7 && r[3]==0x88 && r[4]==2 && r[6]==DIMMER_OK);
    assert(config_request((const uint8_t *)"Kabine ach",10,9,2,r,405)==17 && r[3]==0x89 && r[6]==DIMMER_OK && !memcmp(r+7,"Kabine ach",10));
    assert(!strcmp(cfg.names[2],"Kabine ach"));
    assert(config_request(NULL,0,8,2,r,410)==17 && !memcmp(r+7,"Kabine ach",10));
    const uint8_t ctl[]={'a',0x0A};assert(config_request(ctl,2,9,2,r,415)==17 && r[6]==DIMMER_INVALID && !strcmp(cfg.names[2],"Kabine ach"));
    assert(config_request((const uint8_t *)"x",1,9,4,r,420)==7 && r[6]==DIMMER_INVALID);
    assert(config_request(NULL,0,9,2,r,425)==7 && r[6]==DIMMER_OK && !cfg.names[2][0]);
    /* start option */
    assert(config_request(NULL,0,10,0,r,430)==8 && r[3]==0x8A && r[6]==DIMMER_OK && r[7]==0);
    const uint8_t off[]={1};assert(config_request(off,1,11,0,r,435)==8 && r[6]==DIMMER_OK && r[7]==1 && cfg.start_off);
    const uint8_t two[]={2};assert(config_request(two,1,11,0,r,440)==8 && r[6]==DIMMER_INVALID && r[7]==1);
    assert(config_request(NULL,0,11,0,r,445)==8 && r[6]==DIMMER_INVALID);
    /* without the callback the ops are ignored */
    bridge.output_config=NULL;assert(config_request(NULL,0,4,1,r,450)==0);
}
/** @brief Runs all checks; aborts via assert() on the first failure. */
int main(void) {
    init();group(2,50);assert(calls==1 && !d.channels[0].on && !node.on[0] && node.stats.output_errors==1);
    ready=true;group(2,50);assert(d.channels[0].on && d.channels[0].brightness==5000 && node.on[0] && node.duty[0]==50);
    group(2,0);assert(!d.channels[0].on && d.channels[0].brightness==5000 && !node.on[0] && node.duty[0]==50);
    unsigned before=calls;assert(dimmer_set(&d,1,true,2500,350)==DIMMER_OK);can_bridge_publish(&bridge);
    assert(node.on[1] && node.duty[1]==25 && calls==before); /* Observations must never reapply hardware. */
    dimmer_trip(&d,0,DIMMER_FAULT_OVERCURRENT,360);can_bridge_publish(&bridge);assert(!node.on[0] && (node.fault_mask&1u));
    n2k_frame f=private_request(1,0);n2k_receive(&node,&f,400);assert(d.channels[0].faults==0 && !d.channels[0].on);
    can_bridge_publish(&bridge);assert(!(node.fault_mask&1u)); /* reset: 127501 back to Off */
    n2k_poll(&node,400);bool ack=false;
    for(unsigned j=0;j<sent;j++){n2k_message m={0};n2k_decode_id(frames[j].id,&m);
        if(m.pgn==61184 && m.dst==200){assert(frames[j].data[3]==0x81 && frames[j].data[5]==42 && frames[j].data[6]==DIMMER_OK);ack=true;}}
    assert(ack);
    /* Two steps over 127502/127500: first ON after a trip clears the fault only, second ON switches on. */
    dimmer_trip(&d,0,DIMMER_FAULT_OVERCURRENT,402);group(2,100);
    assert(!d.channels[0].on && d.channels[0].faults==0 && !node.on[0] && !(node.fault_mask&1u));
    group(2,100);assert(d.channels[0].on && node.on[0]);group(2,0);assert(!d.channels[0].on);
    f=private_request(2,0);f.data[6]=5;f.data[7]=1;n2k_receive(&node,&f,410); /* byte 7 (former start MAX) ignored */
    assert(d.channels[0].low_light==500);
    before=calls;f.data[6]=0;n2k_receive(&node,&f,420);assert(calls==before);
    f=private_request(1,0);f.id=n2k_can_id(61184,6,200,255);n2k_receive(&node,&f,430);assert(calls==before);
    f=private_request(1,0);f.data[0]^=1;n2k_receive(&node,&f,440);assert(calls==before);
    f=private_request(1,0);f.data[2]=2;n2k_receive(&node,&f,450);assert(calls==before);
    f=private_request(1,4);n2k_receive(&node,&f,460);assert(calls==before);
    assert(!can_bridge_output(&bridge,4,true,100));assert(!can_bridge_output(&bridge,0,true,101));
    node.settings_dirty=true;uint32_t rev=node.revision;n2k_restart_claim(&node);
    assert(node.state==N2K_CLAIM_PENDING && node.tx_count==0 && node.settings_dirty && node.revision==rev);
    /* N6: PGN 127502 switching must not round a 0.01 % level. */
    init();ready=true;assert(dimmer_set(&d,2,false,3333,500)==DIMMER_OK);can_bridge_publish(&bridge);
    assert(can_bridge_output(&bridge,2,true,node.duty[2]) && d.channels[2].on && d.channels[2].brightness==3333);
    assert(can_bridge_output(&bridge,2,true,node.duty[2]) && d.channels[2].brightness==3333);
    assert(can_bridge_output(&bridge,2,false,node.duty[2]) && !d.channels[2].on && d.channels[2].brightness==3333);
    assert(can_bridge_output(&bridge,2,true,40) && d.channels[2].brightness==4000); /* explicit new percent */
    /* Restore: CAN reports the restored LAST level. */
    init();ready=true;dimmer_snapshot s={0};
    for(unsigned i=0;i<4;i++){s.channels[i].brightness=3000;s.channels[i].low_light=500;}
    s.channels[3].on=true;assert(dimmer_restore(&d,&s));dimmer_restore_try(&d,500);
    can_bridge_publish(&bridge);assert(node.on[3] && node.duty[3]==30 && d.channels[3].brightness==3000);
    update_requests();
    config_requests();
    measurements();
    return 0;
}
