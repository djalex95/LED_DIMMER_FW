/**
 * @file device_id.c
 * @brief Serial number and default name (see device_id.h).
 */
#include "device_id.h"
#include <stdio.h>
#include <string.h>

/* Public API: see device_id.h. */
uint32_t device_serial(const uint32_t uid[3]) {
    uint32_t c=0xFFFFFFFFu;
    for(unsigned w=0;w<3u;w++)
        for(unsigned b=0;b<4u;b++) {
            c^=(uid[w]>>(8u*b))&0xFFu;
            for(unsigned i=0;i<8u;i++) c=(c>>1)^((0u-(c&1u))&0xEDB88320u);
        }
    return ~c;
}
void device_serial_text(uint32_t serial, char out[9]) {
    static const char hex[]="0123456789ABCDEF";
    for(unsigned i=0;i<8u;i++) out[i]=hex[(serial>>(28u-4u*i))&15u];
    out[8]=0;
}
void device_default_name(uint32_t serial, char out[DEVICE_NAME_MAX+1u]) {
    char sn[9];
    device_serial_text(serial,sn);
    memcpy(out,DEVICE_NAME_PREFIX,sizeof DEVICE_NAME_PREFIX-1u);
    memcpy(out+sizeof DEVICE_NAME_PREFIX-1u,sn,9u);
}
bool device_name_valid(const char *name, unsigned length) {
    if(!name || length==0u || length>DEVICE_NAME_MAX || name[0]==' ' || name[length-1u]==' ') return false;
    for(unsigned i=0;i<length;i++) if((unsigned char)name[i]<0x20u || (unsigned char)name[i]>0x7Eu) return false;
    return true;
}
uint32_t device_n2k_unique(uint32_t serial) { return serial&0x1FFFFFu; }
