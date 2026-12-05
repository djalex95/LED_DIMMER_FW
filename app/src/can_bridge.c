#include "can_bridge.h"
#include <string.h>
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
    dimmer_channel state[DIMMER_CHANNELS];b->state(b->context,state);
    for(uint8_t i=0;i<DIMMER_CHANNELS;i++)
        (void)n2k_observe_output(b->node,i,state[i].on,(uint8_t)(((state[i].on ? state[i].level : state[i].brightness)+50u)/100u));
}
void can_bridge_message(void *ctx,const n2k_message *m) {
    can_bridge *b=ctx;n2k_node *n=b->node;
    if(n->state!=N2K_READY || m->pgn!=61184u || m->dst!=n->address ||
       m->src>N2K_MAX_ADDRESS || m->len!=8)return;
    uint16_t vendor=(uint16_t)(n->identity.manufacturer|0x1800u|((uint16_t)n->identity.industry<<13));
    if(m->data[0]!=(uint8_t)vendor || m->data[1]!=(uint8_t)(vendor>>8) ||
       m->data[2]!=1 || (m->data[3]&0x80u))return;
    uint8_t op=m->data[3],ch=m->data[4];
    dimmer_command c={0};c.channel=ch;dimmer_result r=DIMMER_INVALID;
    if(ch<DIMMER_CHANNELS) {
        if(op==1 && m->data[6]==0 && m->data[7]==0) {
            c.kind=DIMMER_CMD_RESET_FAULT;r=b->execute(b->context,&c);
        } else if(op==2 && m->data[6]>=1 && m->data[6]<=100 && m->data[7]<=1) {
            c.kind=DIMMER_CMD_CONFIGURE;c.low_light=(uint16_t)(m->data[6]*100u);
            c.boot_max=m->data[7]!=0;r=b->execute(b->context,&c);
        } else if(op==3 && m->data[6]==0 && m->data[7]==0)r=DIMMER_OK;
    }
    dimmer_channel state[DIMMER_CHANNELS];b->state(b->context,state);
    n2k_message reply=*m;reply.dst=m->src;reply.priority=6;reply.data[3]=(uint8_t)(op|0x80u);
    reply.data[6]=(uint8_t)r;reply.data[7]=ch<DIMMER_CHANNELS ? (uint8_t)state[ch].faults : 255;
    (void)n2k_send(n,&reply);
}
