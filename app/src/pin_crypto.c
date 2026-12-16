/* RFC 5649 section 4, restricted to exactly eight bytes (n=1). */
#include "pin_crypto.h"
#include <string.h>
#include "../../vendor/tiny-aes/aes.h"

void pin_wipe(void *p, unsigned size) {
    volatile uint8_t *v=p;
    while(size--) *v++=0;
}

static void block(const uint8_t key[16], uint8_t data[16], bool decrypt) {
    struct AES_ctx ctx;
    AES_init_ctx(&ctx,key);
    if(decrypt) AES_ECB_decrypt(&ctx,data);
    else AES_ECB_encrypt(&ctx,data);
    pin_wipe(&ctx,sizeof ctx);
}

static const uint8_t aiv[8]={0xa6,0x59,0x59,0xa6,0,0,0,8};

void pin_wrap(const uint8_t key[16], const uint8_t plain[8], uint8_t wrapped[16]) {
    memcpy(wrapped,aiv,8);
    memcpy(wrapped+8,plain,8);
    block(key,wrapped,false);
}

bool pin_unwrap(const uint8_t key[16], const uint8_t wrapped[16], uint8_t plain[8]) {
    uint8_t tmp[16],diff=0;
    memcpy(tmp,wrapped,16);
    block(key,tmp,true);
    for(unsigned i=0;i<8;i++) diff|=tmp[i]^aiv[i];
    if(!diff) memcpy(plain,tmp+8,8);
    pin_wipe(tmp,sizeof tmp);
    return diff==0;
}

/* PRF inputs are fixed-width, distinct domains followed by the chip UID. */
bool pin_prepare(const uint8_t page[48], const uint8_t uid[12], pin_mail *out) {
    memset(out,0,sizeof *out);
    out->factory=UINT32_MAX;
    uint8_t blank=255,ones=255,any=0;
    for(unsigned i=0;i<48;i++) blank&=page[i];
    if(blank==255) { out->state=PIN_EMPTY; return true; }
    for(unsigned i=16;i<32;i++) { ones&=page[i]; any|=page[i]; }
    if(!any || ones==255 || memcmp(page,"CPK1",4) || memcmp(page+4,uid,12)) return false;
    uint8_t factory_key[16]={'F','A','C','1'}, data[8]={0};
    memcpy(factory_key+4,uid,12);
    block(page+16,factory_key,false);
    bool ok=pin_unwrap(factory_key,page+32,data) && !memcmp(data+4,"PIN1",4);
    uint32_t pin;
    memcpy(&pin,data,4);
    pin_wipe(factory_key,sizeof factory_key);
    pin_wipe(data,sizeof data);
    if(!ok || (pin!=UINT32_MAX && pin>999999u)) return false;
    memcpy(out->kek,"BLE1",4);
    memcpy(out->kek+4,uid,12);
    block(page+16,out->kek,false);
    out->factory=pin;
    out->state=PIN_READY;
    return true;
}

/* Page 5 may override the factory value, never the device key on page 6. */
bool pin_resolve(const uint8_t page[48], const uint8_t extra[16], const uint8_t uid[12], pin_mail *out) {
    if(!pin_prepare(page,uid,out)) return false;
    uint8_t erased=255;
    for(unsigned i=0;i<16;i++) erased&=extra[i];
    if(erased==255) return true;
    if(out->state!=PIN_READY) return false;
    uint8_t copy[48];
    memcpy(copy,page,32);
    memcpy(copy+32,extra,16);
    bool ok=pin_prepare(copy,uid,out) && out->factory!=UINT32_MAX;
    pin_wipe(copy,sizeof copy);
    return ok;
}
