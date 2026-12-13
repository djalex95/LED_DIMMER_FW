/**
 * @file proteus.c
 * @brief Proteus-IV frame codec (see proteus.h).
 */
#include "proteus.h"
#include <string.h>

/* Public API: see proteus.h. */
void proteus_decoder_reset(proteus_decoder *d) { d->pos=0; d->cs=0; }

bool proteus_decoder_feed(proteus_decoder *d, uint8_t b) {
    if(d->pos==0u) {
        if(b!=PROTEUS_STX) return false; /* resynchronise on the next STX */
        d->cs=b; d->pos=1u; return false;
    }
    if(d->pos==1u) { d->frame.cmd=b; d->cs^=b; d->pos=2u; return false; }
    if(d->pos==2u) { d->frame.length=b; d->cs^=b; d->pos=3u; return false; }
    if(d->pos==3u) {
        d->frame.length|=(uint16_t)((uint16_t)b<<8); d->cs^=b; d->pos=4u;
        if(d->frame.length>PROTEUS_MAX_PAYLOAD) { d->errors++; proteus_decoder_reset(d); }
        return false;
    }
    uint16_t index=(uint16_t)(d->pos-4u);
    if(index<d->frame.length) { d->frame.payload[index]=b; d->cs^=b; d->pos++; return false; }
    bool ok=b==d->cs;
    if(!ok) d->errors++;
    proteus_decoder_reset(d);
    return ok;
}

size_t proteus_encode(uint8_t cmd, const uint8_t *payload, uint16_t length, uint8_t *out, size_t size) {
    if(!out || (length && !payload) || (size_t)length+PROTEUS_OVERHEAD>size) return 0;
    out[0]=PROTEUS_STX; out[1]=cmd; out[2]=(uint8_t)length; out[3]=(uint8_t)(length>>8);
    if(length) memcpy(out+4,payload,length);
    uint8_t cs=0;
    for(size_t i=0;i<4u+length;i++) cs^=out[i];
    out[4u+length]=cs;
    return (size_t)length+PROTEUS_OVERHEAD;
}
