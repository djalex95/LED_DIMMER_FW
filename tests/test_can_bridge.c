#include "can_bridge.h"
#include <assert.h>
#include <string.h>
static dimmer d;static n2k_node node;static can_bridge bridge;
static bool ready;static unsigned calls,sent;static n2k_frame frames[256];
static dimmer_result apply(void *ctx,unsigned ch,bool on,uint16_t value) {
    (void)ctx;(void)ch;(void)value;return on && !ready ? DIMMER_NOT_READY : DIMMER_OK;
}
static dimmer_result execute(void *ctx,const dimmer_command *c) {
    (void)ctx;calls++;
    if(c->kind==DIMMER_CMD_SET)return dimmer_set(&d,c->channel,c->on,c->brightness,400);
    if(c->kind==DIMMER_CMD_CONFIGURE)return dimmer_configure(&d,c->channel,c->low_light,c->boot_max,400);
    if(c->kind==DIMMER_CMD_RESET_FAULT)return dimmer_reset_fault(&d,c->channel);
    return DIMMER_INVALID;
}
static void state(void *ctx,dimmer_channel out[DIMMER_CHANNELS]) {(void)ctx;memcpy(out,d.channels,sizeof d.channels);}
static bool send_frame(void *ctx,const n2k_frame *f) {(void)ctx;assert(sent<256);frames[sent++]=*f;return true;}
static void init(void) {
    calls=sent=0;ready=false;dimmer_init(&d,apply,NULL);
    n2k_identity i={0};i.channels=4;i.dimmable_mask=15;i.manufacturer=2042;i.industry=4;i.unique_number=1;
    n2k_settings s={0};s.address=40;bridge=(can_bridge){&node,NULL,execute,state};
    n2k_callbacks cb={&bridge,send_frame,can_bridge_output,can_bridge_message,NULL};
    assert(n2k_init(&node,&i,&s,&cb,0));n2k_poll(&node,0);n2k_poll(&node,251);assert(node.state==N2K_READY);
}
static void group(uint8_t on,uint8_t duty) {
    /* Actual Cerbo Group Function fast-packet, not a direct callback invocation. */
    uint8_t bytes[12]={1,0x0c,0xf2,1,0xf8,3,2,0,3,on,6,duty};
    n2k_frame a={0},b={0};a.id=b.id=n2k_can_id(N2K_PGN_GROUP,3,200,node.address);a.dlc=b.dlc=8;
    a.data[0]=0;a.data[1]=12;memcpy(a.data+2,bytes,6);
    b.data[0]=1;memcpy(b.data+1,bytes+6,6);b.data[7]=255;
    n2k_receive(&node,&a,300);n2k_receive(&node,&b,301);can_bridge_publish(&bridge);
}
static n2k_frame private_request(uint8_t op,uint8_t ch) {
    uint16_t vendor=(uint16_t)(2042u|0x1800u|(4u<<13));
    n2k_frame f={0};f.id=n2k_can_id(61184,6,200,40);f.dlc=8;
    f.data[0]=(uint8_t)vendor;f.data[1]=(uint8_t)(vendor>>8);f.data[2]=1;f.data[3]=op;f.data[4]=ch;f.data[5]=42;return f;
}
int main(void) {
    init();group(2,50);assert(calls==1 && !d.channels[0].on && !node.on[0] && node.stats.output_errors==1);
    ready=true;group(2,50);assert(d.channels[0].on && d.channels[0].brightness==5000 && node.on[0] && node.duty[0]==50);
    group(2,0);assert(!d.channels[0].on && d.channels[0].brightness==5000 && !node.on[0] && node.duty[0]==50);
    unsigned before=calls;assert(dimmer_set(&d,1,true,2500,350)==DIMMER_OK);can_bridge_publish(&bridge);
    assert(node.on[1] && node.duty[1]==25 && calls==before); /* Observations must never reapply hardware. */
    dimmer_trip(&d,0,DIMMER_FAULT_OVERCURRENT,360);group(2,100);assert(!node.on[0]);
    n2k_frame f=private_request(1,0);n2k_receive(&node,&f,400);assert(d.channels[0].faults==0 && !d.channels[0].on);
    n2k_poll(&node,400);bool ack=false;
    for(unsigned j=0;j<sent;j++){n2k_message m={0};n2k_decode_id(frames[j].id,&m);
        if(m.pgn==61184 && m.dst==200){assert(frames[j].data[3]==0x81 && frames[j].data[5]==42 && frames[j].data[6]==DIMMER_OK);ack=true;}}
    assert(ack);
    f=private_request(2,0);f.data[6]=5;f.data[7]=1;n2k_receive(&node,&f,410);
    assert(d.channels[0].low_light==500 && d.channels[0].boot_max);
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
    /* MAX start: CAN reports the applied 100 %, not the stored LAST value. */
    init();ready=true;dimmer_snapshot s={0};
    for(unsigned i=0;i<4;i++){s.channels[i].brightness=3000;s.channels[i].low_light=500;}
    s.channels[3].on=true;s.channels[3].boot_max=true;assert(dimmer_restore(&d,&s));dimmer_restore_try(&d,500);
    can_bridge_publish(&bridge);assert(node.on[3] && node.duty[3]==100 && d.channels[3].brightness==3000);
    return 0;
}
