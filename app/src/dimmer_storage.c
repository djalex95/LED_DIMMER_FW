/**
 * @file dimmer_storage.c
 * @brief Encoding of the dimmer snapshot (schema 1, 24 bytes; see dimmer_storage.h).
 */
#include "dimmer_storage.h"
#include <string.h>
/* Per channel 6 bytes: on, brightness lo/hi, low_light lo/hi, boot_max. */
bool dimmer_storage_encode(const dimmer_snapshot *s,settings_value *v) {
    if(!s || !v)return false;
    settings_value out={0};out.key=SETTINGS_KEY_DIMMER;out.schema=1;out.length=24;
    for(unsigned i=0;i<4;i++) {
        uint16_t b=s->channels[i].brightness,l=s->channels[i].low_light;
        if(b<DIMMER_MIN_LIGHT || b>DIMMER_FULL_SCALE || l<DIMMER_MIN_LIGHT || l>DIMMER_FULL_SCALE)return false;
        uint8_t *p=out.data+i*6;p[0]=s->channels[i].on ? 1u : 0u;p[1]=(uint8_t)b;p[2]=(uint8_t)(b>>8);p[3]=(uint8_t)l;p[4]=(uint8_t)(l>>8);p[5]=s->channels[i].boot_max ? 1u : 0u;
    }
    *v=out;return true;
}
bool dimmer_storage_decode(const settings_value *v,dimmer_snapshot *s) {
    if(!v || !s || v->key!=SETTINGS_KEY_DIMMER || v->schema!=1 || v->length!=24)return false;
    dimmer_snapshot out={0};
    for(unsigned i=0;i<4;i++) {
        const uint8_t *p=v->data+i*6;uint16_t b=(uint16_t)(p[1]|p[2]<<8),l=(uint16_t)(p[3]|p[4]<<8);
        if(p[0]>1 || p[5]>1 || b<DIMMER_MIN_LIGHT || b>DIMMER_FULL_SCALE || l<DIMMER_MIN_LIGHT || l>DIMMER_FULL_SCALE)return false;
        out.channels[i].on=p[0]!=0;out.channels[i].brightness=b;out.channels[i].low_light=l;out.channels[i].boot_max=p[5]!=0;
    }
    *s=out;return true;
}
