/**
 * @file output_config.c
 * @brief Encoding of the output configuration (see output_config.h).
 */
#include "output_config.h"
#include <string.h>

#define CH_MASK ((1u<<DIMMER_CHANNELS)-1u)
/* Public API: see output_config.h. */
void output_config_default(output_config *c) {
    memset(c,0,sizeof *c);
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) c->trip_ma[i]=OUTPUT_TRIP_DEFAULT_MA;
    c->enabled=(uint8_t)CH_MASK; c->pwm_hz=PWM_HZ_DEFAULT;
}
bool output_config_trip_valid(uint32_t ma) {
    return ma>=OUTPUT_TRIP_MIN_MA && ma<=OUTPUT_TRIP_MAX_MA && ma%OUTPUT_TRIP_STEP_MA==0u;
}
uint16_t output_config_hw_trip(const output_config *c) {
    uint32_t ma=0;
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) if(c->trip_ma[i]>ma) ma=c->trip_ma[i];
    ma+=OUTPUT_HW_TRIP_MARGIN_MA;
    if(ma<OUTPUT_HW_TRIP_MIN_MA) ma=OUTPUT_HW_TRIP_MIN_MA;
    if(ma>OUTPUT_HW_TRIP_MAX_MA) ma=OUTPUT_HW_TRIP_MAX_MA;
    return (uint16_t)ma;
}
bool output_config_name_valid(const char *name, unsigned length) {
    if(length>OUTPUT_NAME_MAX || (length && !name)) return false;
    for(unsigned i=0;i<length;i++) { uint8_t b=(uint8_t)name[i]; if(b<0x20u || b==0x7Fu) return false; }
    return true;
}
bool output_config_valid(const output_config *c) {
    if(!c || (c->enabled&~CH_MASK) || (c->linear&~CH_MASK) || (c->on_off&~CH_MASK)) return false;
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
        size_t n=0; while(n<=OUTPUT_NAME_MAX && c->names[i][n]) n++;
        if(!output_config_trip_valid(c->trip_ma[i]) || n>OUTPUT_NAME_MAX || !output_config_name_valid(c->names[i],(unsigned)n)) return false;
    }
    return true;
}
static void put16(uint8_t *p, uint16_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0]|(uint16_t)p[1]<<8); }
#define NAMES_AT (2u*DIMMER_CHANNELS+2u)
#define SCHEMA4_LENGTH (NAMES_AT+DIMMER_CHANNELS*OUTPUT_NAME_MAX)
bool output_config_encode(const output_config *c, settings_value *v) {
    if(!v || !output_config_valid(c)) return false;
    settings_value out; memset(&out,0,sizeof out);
    out.key=SETTINGS_KEY_OUTPUT; out.schema=OUTPUT_CONFIG_SCHEMA; out.length=SCHEMA4_LENGTH;
    uint8_t *d=out.data;
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) put16(d+2u*i,c->trip_ma[i]);
    d[2u*DIMMER_CHANNELS]=(uint8_t)(c->enabled|c->linear<<4); d[2u*DIMMER_CHANNELS+1u]=(uint8_t)(c->on_off|(c->start_off ? 0x80u : 0u));
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) memcpy(d+NAMES_AT+i*OUTPUT_NAME_MAX,c->names[i],strlen(c->names[i]));
    *v=out; return true;
}
bool output_config_decode(const settings_value *v, output_config *c) {
    if(!v || !c || v->key!=SETTINGS_KEY_OUTPUT) return false;
    unsigned n=2u*DIMMER_CHANNELS;
    if(!(v->schema==1u && v->length==n+1u) && !(v->schema==2u && v->length==n+4u) &&
       !(v->schema==3u && v->length==n+7u) && !(v->schema==OUTPUT_CONFIG_SCHEMA && v->length==SCHEMA4_LENGTH)) return false;
    output_config out; output_config_default(&out);
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
        uint16_t ma=get16(v->data+2u*i);
        /* Preserve valid legacy records without accepting oversized new requests. */
        if(ma>9500u || ma%OUTPUT_TRIP_STEP_MA) return false;
        out.trip_ma[i]=ma>OUTPUT_TRIP_MAX_MA ? OUTPUT_TRIP_MAX_MA : ma;
    }
    const uint8_t *d=v->data+n;
    if(v->schema==OUTPUT_CONFIG_SCHEMA) {
        if(d[1]&0x70u) return false;
        out.enabled=(uint8_t)(d[0]&0x0Fu); out.linear=(uint8_t)(d[0]>>4); out.on_off=(uint8_t)(d[1]&0x0Fu); out.start_off=(d[1]&0x80u)!=0u;
        for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
            const uint8_t *p=v->data+NAMES_AT+i*OUTPUT_NAME_MAX; unsigned len=0;
            while(len<OUTPUT_NAME_MAX && p[len]) len++;
            for(unsigned k=len;k<OUTPUT_NAME_MAX;k++) if(p[k]) return false; /* padding must be 0 */
            memcpy(out.names[i],p,len); out.names[i][len]=0;
        }
    } else {
        out.enabled=d[0];
        if(v->schema>=2u) out.linear=d[1];
        if(v->schema>=3u) out.on_off=d[4];
    }
    if(!output_config_valid(&out)) return false;
    *c=out; return true;
}
