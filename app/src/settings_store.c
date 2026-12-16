/**
 * @file settings_store.c
 * @brief Power-fail safe key/value store in two 256-byte EEPROM slots (A/B).
 *
 * Slot layout (format "LDS1"):
 * | Offset  | Content                                              |
 * |---------|------------------------------------------------------|
 * | 0..3    | magic "LDS1"                                         |
 * | 4       | format version (1, or 3 with records starting at byte 12)                                   |
 * | 5       | reserved (0)                                         |
 * | 6..7    | payload length                                       |
 * | 8..11   | generation counter (higher = newer, wrap-safe)       |
 * | 12..15  | reserved (0)                                         |
 * | 16..247 | records: key, schema, length (u16), data             |
 * | 248..251| CRC-32 over bytes 0..247                             |
 * | 255     | commit marker 0xA5, written last                     |
 *
 * A write always goes to the inactive slot: clear marker, write and verify the
 * block, then set the marker. A power loss leaves the old slot valid.
 * Old "N2KS" records of the NMEA library are migrated read-only.
 */
#include "settings_store.h"
#include <string.h>
/* Slot geometry, see file header. */
#define SLOT 256u
#define HEADER 16u
#define PAYLOAD_END 248u
#define MARK 0xa5u
/* Little-endian helpers. */
static uint16_t get16(const uint8_t *p){return (uint16_t)((uint16_t)p[0]|(uint16_t)p[1]<<8);}
static uint32_t get32(const uint8_t *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static void put16(uint8_t *p,uint16_t v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);}
static void put32(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(i*8));}
/** @brief CRC-32 (IEEE 802.3, reflected, init/xorout 0xFFFFFFFF). */
uint32_t settings_crc32(const uint8_t *p,size_t n){
    uint32_t c=UINT32_MAX;
    while(n--){c^=*p++;for(unsigned i=0;i<8;i++)c=(c>>1)^((0u-(c&1u))&0xedb88320u);}
    return ~c;
}
/**
 * @brief Validates one slot and extracts its records.
 * @param b Slot content (256 bytes).
 * @param v Receives up to SETTINGS_KEYS values.
 * @return STORE_OK, STORE_CORRUPT or STORE_UNSUPPORTED (newer format).
 */
static store_result decode(const uint8_t *b,settings_value *v){
    memset(v,0,sizeof(settings_value)*SETTINGS_KEYS);
    if(b[255]!=MARK || memcmp(b,"LDS1",4) || get32(b+248)!=settings_crc32(b,248))return STORE_CORRUPT;
    if(b[4]!=1 && b[4]!=3)return STORE_UNSUPPORTED;
    unsigned n=get16(b+6),pos=b[4]==3 ? 12u : HEADER,end=pos+n;
    if(b[5] || end>PAYLOAD_END)return STORE_CORRUPT;
    for(unsigned i=12;i<pos;i++)if(b[i])return STORE_CORRUPT;
    unsigned count=0;
    while(pos<end){
        if(end-pos<4 || count==SETTINGS_KEYS)return STORE_CORRUPT;
        uint8_t key=b[pos],schema=b[pos+1];unsigned len=get16(b+pos+2);pos+=4;
        if(!key || !schema || len>SETTINGS_VALUE_MAX || len>end-pos)return STORE_CORRUPT;
        for(unsigned j=0;j<count;j++)if(v[j].key==key)return STORE_CORRUPT;
        v[count].key=key;v[count].schema=schema;v[count].length=(uint16_t)len;
        memcpy(v[count].data,b+pos,len);count++;pos+=len;
    }
    return STORE_OK;
}
/** @brief Wrap-safe comparison of generation counters: true if @p a is newer than @p b. */
static bool newer(uint32_t a,uint32_t b){uint32_t d=a-b;return d && d<0x80000000u;}
/* Public API: see settings_store.h. Picks the newest valid slot. */
store_result settings_open(settings_store *s,settings_io io){
    uint8_t blocks[2][SLOT];settings_value a[SETTINGS_KEYS],b[SETTINGS_KEYS];
    memset(s,0,sizeof *s);s->io=io;s->active_slot=-1;
    if(!io.read || !io.write || !io.read(io.context,0,blocks[0],SLOT) || !io.read(io.context,SLOT,blocks[1],SLOT))return STORE_IO_ERROR;
    store_result ra=decode(blocks[0],a),rb=decode(blocks[1],b);
    /* Never overwrite a recognised but newer format, even if an old slot survives. */
    if(ra==STORE_UNSUPPORTED || rb==STORE_UNSUPPORTED)return STORE_UNSUPPORTED;
    if(ra==STORE_OK || rb==STORE_OK){
        int slot=ra==STORE_OK ? 0 : 1;
        if(ra==STORE_OK && rb==STORE_OK && newer(get32(blocks[1]+8),get32(blocks[0]+8)))slot=1;
        s->refresh_backup=blocks[slot][4]==3 && (blocks[1-slot][4]!=3 ||
            (slot ? ra : rb)!=STORE_OK);
        memcpy(s->values,slot ? b : a,sizeof s->values);s->generation=get32(blocks[slot]+8);s->active_slot=slot;s->writable=true;return STORE_OK;
    }
    /* Read-only migration of the old N2KS records. Keep legacy source slot intact
       until the first new-format commit to the other slot succeeds. */
    bool legacy[2]={false,false};
    for(unsigned i=0;i<2;i++){
        uint8_t *p=blocks[i];legacy[i]=p[255]==MARK && !memcmp(p,"N2KS",4) && p[4]==1 && !p[5] && get16(p+6)==134 && get32(p+146)==settings_crc32(p,146);
    }
    if(legacy[0] || legacy[1]){
        int slot=legacy[0] ? 0 : 1;
        if(legacy[0] && legacy[1] && newer(get32(blocks[1]+8),get32(blocks[0]+8)))slot=1;
        s->values[0].key=SETTINGS_KEY_N2K;s->values[0].schema=1;s->values[0].length=134;
        memcpy(s->values[0].data,blocks[slot]+12,134);s->active_slot=slot;s->generation=get32(blocks[slot]+8);s->writable=true;return STORE_OK;
    }
    /* A slot counts only once its commit marker is set (written last). A slot with marker but broken
       content is corrupt; slots without marker are only interrupted first writes and count as empty. */
    for(unsigned i=0;i<2;i++)if(blocks[i][255]==MARK)return STORE_CORRUPT;
    s->writable=true;return STORE_EMPTY;
}
store_result settings_get(const settings_store *s,uint8_t key,settings_value *out){
    if(!s || !key || !out)return STORE_INVALID;
    for(unsigned i=0;i<SETTINGS_KEYS;i++)if(s->values[i].key==key){*out=s->values[i];return STORE_OK;}
    return STORE_NOT_FOUND;
}
/* Writes the records @p values into the inactive slot, then commits with the marker byte;
   on success they become the cached records. */
static store_result commit(settings_store *s,const settings_value *values){
    uint8_t block[SLOT]={0},verify[SLOT];
    unsigned header=HEADER;
    for(unsigned i=0;i<SETTINGS_KEYS;i++)
        if(values[i].key==4 && values[i].schema==2) header=12;
    unsigned pos=header;
    for(unsigned i=0;i<SETTINGS_KEYS;i++){
        const settings_value *v=&values[i];
        if(!v->key)continue;
        if(pos+4u+v->length>PAYLOAD_END)return STORE_FULL;
        block[pos]=v->key;block[pos+1]=v->schema;put16(block+pos+2,v->length);memcpy(block+pos+4,v->data,v->length);pos+=4u+v->length;
    }
    memcpy(block,"LDS1",4);block[4]=header==HEADER ? 1u : 3u;put16(block+6,(uint16_t)(pos-header));put32(block+8,s->generation+1u);put32(block+248,settings_crc32(block,248));
    uint16_t base=s->active_slot==0 ? SLOT : 0;
    uint8_t marker=0;
    s->writable=false; /* any IO error requires reload, including lost final ACK */
    if(!s->io.write(s->io.context,(uint16_t)(base+255),&marker,1) || !s->io.read(s->io.context,(uint16_t)(base+255),&marker,1) || marker)return STORE_IO_ERROR;
    if(!s->io.write(s->io.context,base,block,255) || !s->io.read(s->io.context,base,verify,255) || memcmp(block,verify,255))return STORE_IO_ERROR;
    marker=MARK;
    if(!s->io.write(s->io.context,(uint16_t)(base+255),&marker,1) || !s->io.read(s->io.context,(uint16_t)(base+255),&marker,1) || marker!=MARK)return STORE_IO_ERROR;
    memcpy(s->values,values,sizeof s->values);s->generation++;s->active_slot=base ? 1 : 0;s->writable=true;return STORE_OK;
}
/* Rewrites all records into the inactive slot, then commits with the marker byte. */
store_result settings_refresh(settings_store *s){
    if(!s || !s->writable)return STORE_NOT_READY;
    settings_value copy[SETTINGS_KEYS];
    memcpy(copy,s->values,sizeof copy);
    return commit(s,copy);
}
store_result settings_put(settings_store *s,const settings_value *value){
    if(!s || !value || !value->key || !value->schema || value->length>SETTINGS_VALUE_MAX)return STORE_INVALID;
    if(!s->writable)return STORE_NOT_READY;
    int replace=-1,empty=-1;
    for(unsigned i=0;i<SETTINGS_KEYS;i++){
        if(s->values[i].key==value->key)replace=(int)i;
        if(!s->values[i].key && empty<0)empty=(int)i;
    }
    if(replace>=0 && s->values[replace].schema==value->schema && s->values[replace].length==value->length && !memcmp(s->values[replace].data,value->data,value->length))return STORE_OK;
    if(replace<0)replace=empty;
    if(replace<0)return STORE_FULL;
    static settings_value next[SETTINGS_KEYS]; /* single owner (see header); keeps ~800 bytes off the stack */
    memcpy(next,s->values,sizeof next);next[replace]=*value;
    return commit(s,next);
}
store_result settings_remove(settings_store *s,uint32_t key_mask){
    if(!s)return STORE_INVALID;
    if(!s->writable)return STORE_NOT_READY;
    static settings_value next[SETTINGS_KEYS];
    bool any=false;
    memcpy(next,s->values,sizeof next);
    for(unsigned i=0;i<SETTINGS_KEYS;i++)
        if(next[i].key && next[i].key<32u && (key_mask>>next[i].key)&1u){memset(&next[i],0,sizeof next[i]);any=true;}
    return any ? commit(s,next) : STORE_OK;
}
