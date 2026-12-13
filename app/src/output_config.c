/**
 * @file output_config.c
 * @brief Encoding of the output configuration (see output_config.h).
 */
#include "output_config.h"
#include <string.h>

/* Public API: see output_config.h. */
void output_config_default(output_config *c) {
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) c->trip_ma[i]=OUTPUT_TRIP_DEFAULT_MA;
    c->enabled=(uint8_t)((1u<<DIMMER_CHANNELS)-1u);
}
bool output_config_trip_valid(uint32_t ma) {
    return ma>=OUTPUT_TRIP_MIN_MA && ma<=OUTPUT_TRIP_MAX_MA && ma%OUTPUT_TRIP_STEP_MA==0u;
}
bool output_config_encode(const output_config *c, settings_value *v) {
    if(!c || !v || (c->enabled>>DIMMER_CHANNELS)) return false;
    settings_value out; memset(&out,0,sizeof out);
    out.key=SETTINGS_KEY_OUTPUT; out.schema=OUTPUT_CONFIG_SCHEMA; out.length=2u*DIMMER_CHANNELS+1u;
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
        if(!output_config_trip_valid(c->trip_ma[i])) return false;
        out.data[2u*i]=(uint8_t)c->trip_ma[i]; out.data[2u*i+1u]=(uint8_t)(c->trip_ma[i]>>8);
    }
    out.data[2u*DIMMER_CHANNELS]=c->enabled;
    *v=out; return true;
}
bool output_config_decode(const settings_value *v, output_config *c) {
    if(!v || !c || v->key!=SETTINGS_KEY_OUTPUT || v->schema!=OUTPUT_CONFIG_SCHEMA || v->length!=2u*DIMMER_CHANNELS+1u) return false;
    output_config out;
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
        out.trip_ma[i]=(uint16_t)(v->data[2u*i]|(uint16_t)v->data[2u*i+1u]<<8);
        if(!output_config_trip_valid(out.trip_ma[i])) return false;
    }
    out.enabled=v->data[2u*DIMMER_CHANNELS];
    if(out.enabled>>DIMMER_CHANNELS) return false;
    *c=out; return true;
}
