/**
 * @file output_config.c
 * @brief Encoding of the output configuration (see output_config.h).
 */
#include "output_config.h"
#include <string.h>

#define CH_MASK ((1u<<DIMMER_CHANNELS)-1u)
/* Public API: see output_config.h. */
void output_config_default(output_config *c) {
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) c->trip_ma[i]=OUTPUT_TRIP_DEFAULT_MA;
    c->enabled=(uint8_t)CH_MASK;
    c->linear=0; c->pwm_hz=PWM_HZ_DEFAULT; c->on_off=0; c->hw_trip_ma=OUTPUT_HW_TRIP_DEFAULT_MA;
}
bool output_config_trip_valid(uint32_t ma) {
    return ma>=OUTPUT_TRIP_MIN_MA && ma<=OUTPUT_TRIP_MAX_MA && ma%OUTPUT_TRIP_STEP_MA==0u;
}
bool output_config_hw_trip_valid(uint32_t ma) {
    return ma>=OUTPUT_HW_TRIP_MIN_MA && ma<=OUTPUT_HW_TRIP_MAX_MA && ma%OUTPUT_TRIP_STEP_MA==0u;
}
bool output_config_valid(const output_config *c) {
    if(!c || (c->enabled&~CH_MASK) || (c->linear&~CH_MASK) || (c->on_off&~CH_MASK) ||
       !pwm_hz_valid(c->pwm_hz) || !output_config_hw_trip_valid(c->hw_trip_ma)) return false;
    for(unsigned i=0;i<DIMMER_CHANNELS;i++)
        if(!output_config_trip_valid(c->trip_ma[i]) || c->trip_ma[i]>c->hw_trip_ma) return false;
    return true;
}
static void put16(uint8_t *p, uint16_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0]|(uint16_t)p[1]<<8); }
bool output_config_encode(const output_config *c, settings_value *v) {
    if(!v || !output_config_valid(c)) return false;
    settings_value out; memset(&out,0,sizeof out);
    out.key=SETTINGS_KEY_OUTPUT; out.schema=OUTPUT_CONFIG_SCHEMA; out.length=2u*DIMMER_CHANNELS+7u;
    uint8_t *d=out.data;
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) put16(d+2u*i,c->trip_ma[i]);
    d+=2u*DIMMER_CHANNELS;
    d[0]=c->enabled; d[1]=c->linear; put16(d+2,c->pwm_hz); d[4]=c->on_off; put16(d+5,c->hw_trip_ma);
    *v=out; return true;
}
bool output_config_decode(const settings_value *v, output_config *c) {
    if(!v || !c || v->key!=SETTINGS_KEY_OUTPUT) return false;
    unsigned n=2u*DIMMER_CHANNELS;
    if(!(v->schema==1u && v->length==n+1u) && !(v->schema==2u && v->length==n+4u) &&
       !(v->schema==OUTPUT_CONFIG_SCHEMA && v->length==n+7u)) return false;
    output_config out; output_config_default(&out);
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) out.trip_ma[i]=get16(v->data+2u*i);
    const uint8_t *d=v->data+n;
    out.enabled=d[0];
    if(v->schema>=2u) { out.linear=d[1]; out.pwm_hz=get16(d+2); }
    if(v->schema>=3u) { out.on_off=d[4]; out.hw_trip_ma=get16(d+5); }
    if(!output_config_valid(&out)) return false;
    *c=out; return true;
}
