/**
 * @file dimmer_storage.c
 * @brief Encoding of the dimmer snapshot (schema 3, 11 bytes; see dimmer_storage.h).
 */
#include "dimmer_storage.h"
#include <string.h>
bool dimmer_storage_encode(const dimmer_snapshot *s,settings_value *v) {
    if(!s || !v)return false;
    settings_value out={0};out.key=SETTINGS_KEY_DIMMER;out.schema=DIMMER_STORAGE_SCHEMA;out.length=DIMMER_STORAGE_LENGTH;
    uint16_t low=s->channels[0].low_light;
    for(unsigned i=1;i<4;i++) {
        if(s->channels[i].low_light!=low){out.schema=2;out.length=17;}
    }
    const bool shared=out.schema==DIMMER_STORAGE_SCHEMA;
    if(shared){out.data[9]=(uint8_t)low;out.data[10]=(uint8_t)(low>>8);}
    uint8_t flags=0;
    for(unsigned i=0;i<4;i++) {
        uint16_t b=s->channels[i].brightness,l=s->channels[i].low_light;
        if(b<DIMMER_MIN_LIGHT || b>DIMMER_FULL_SCALE || l<DIMMER_MIN_LIGHT || l>DIMMER_FULL_SCALE)return false;
        if(s->channels[i].on)flags|=(uint8_t)(1u<<i);
        uint8_t *p=out.data+1+i*(shared?2u:4u);p[0]=(uint8_t)b;p[1]=(uint8_t)(b>>8);
        if(!shared){p[2]=(uint8_t)l;p[3]=(uint8_t)(l>>8);}
    }
    out.data[0]=flags;*v=out;return true;
}
bool dimmer_storage_decode(const settings_value *v,dimmer_snapshot *s) {
    if(!v || !s || v->key!=SETTINGS_KEY_DIMMER)return false;
    dimmer_snapshot out={0};
    if(v->schema==1 && v->length==24) {
        /* Schema 1: per channel on, brightness, low-light, boot_max. MAX is gone: start with LAST. */
        for(unsigned i=0;i<4;i++) {
            const uint8_t *p=v->data+i*6;uint16_t b=(uint16_t)(p[1]|p[2]<<8),l=(uint16_t)(p[3]|p[4]<<8);
            if(p[0]>1 || p[5]>1 || b<DIMMER_MIN_LIGHT || b>DIMMER_FULL_SCALE || l<DIMMER_MIN_LIGHT || l>DIMMER_FULL_SCALE)return false;
            out.channels[i].on=p[0]!=0;out.channels[i].brightness=b;out.channels[i].low_light=l;
        }
    } else if((v->schema==DIMMER_STORAGE_SCHEMA && v->length==DIMMER_STORAGE_LENGTH) ||
              (v->schema==2 && v->length==17)) {
        const bool shared=v->schema==DIMMER_STORAGE_SCHEMA;
        uint8_t flags=v->data[0];
        if(flags&0xF0u)return false;
        for(unsigned i=0;i<4;i++) {
            const uint8_t *p=v->data+1+i*(shared?2u:4u);
            const uint8_t *q=shared?v->data+9:p+2;
            uint16_t b=(uint16_t)(p[0]|p[1]<<8),l=(uint16_t)(q[0]|q[1]<<8);
            if(b<DIMMER_MIN_LIGHT || b>DIMMER_FULL_SCALE || l<DIMMER_MIN_LIGHT || l>DIMMER_FULL_SCALE)return false;
            out.channels[i].on=((flags>>i)&1u)!=0;out.channels[i].brightness=b;out.channels[i].low_light=l;
        }
    } else return false;
    *s=out;return true;
}
