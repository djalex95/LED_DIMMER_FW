/**
 * @file test_settings.c
 * @brief Host test of settings_store.c, dimmer_storage.c and the M24C04 page access
 *        on a 512-byte EEPROM model, including power loss at every byte and lost write ACKs.
 */
#include "settings_store.h"
#include "dimmer_storage.h"
#include "n2k_persistence.h"
#include "n2k_m24c04.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint8_t bytes[512]; int remaining; bool read_error, lost_ack; unsigned written; } memory;
/** @brief EEPROM model read (fails if read_error is set). */
static bool read_mem(void *ctx,uint16_t off,uint8_t *p,size_t n){memory *m=ctx;if(m->read_error || off+n>512)return false;memcpy(p,m->bytes+off,n);return true;}
/** @brief EEPROM model write; stops after `remaining` bytes to simulate power loss. */
static bool write_mem(void *ctx,uint16_t off,const uint8_t *p,size_t n){
    memory *m=ctx;if(off+n>512)return false;
    for(size_t i=0;i<n;i++){if(m->remaining==0)return false;m->bytes[off+i]=p[i];m->written++;if(m->remaining>0)m->remaining--;}
    return !(m->lost_ack && n==1 && p[0]==0xa5);
}
/** @brief Erased EEPROM (0xFF), no fault injection. */
static void fresh(memory *m){memset(m,0,sizeof *m);memset(m->bytes,0xff,512);m->remaining=-1;}
/** @brief settings_io bound to the model. */
static settings_io io(memory *m){settings_io x={m,read_mem,write_mem};return x;}
static void put32(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(i*8));}
/** @brief Output driver that reports NOT_READY while *ctx is true. */
static dimmer_result fake_apply(void *ctx,unsigned i,bool on,uint16_t value){(void)i;(void)value;return on && *(bool *)ctx ? DIMMER_NOT_READY : DIMMER_OK;}
/** @brief Snapshot with LAST 35 % and low light 5 % on all channels. */
static void defaults(dimmer_snapshot *s){memset(s,0,sizeof *s);for(unsigned i=0;i<4;i++){s->channels[i].brightness=3500;s->channels[i].low_light=500;}}
/* Verify page and A8-bank handling in the actual reusable M24C04 backend. */
/** @brief M24C04 page read callback on the model (device 0x50/0x51 = upper address bit). */
static bool page_read(void *ctx,uint8_t dev,uint8_t addr,uint8_t *p,size_t n){assert(dev==0x50 || dev==0x51);assert(addr+n<=256);return read_mem(ctx,(uint16_t)(((dev&1u)<<8)|addr),p,n);}
/** @brief M24C04 page write callback; asserts that no write crosses a 16-byte page. */
static bool page_write(void *ctx,uint8_t dev,uint8_t addr,const uint8_t *p,size_t n){assert(n<=16u-(addr&15u));assert(dev==0x50 || dev==0x51);return write_mem(ctx,(uint16_t)(((dev&1u)<<8)|addr),p,n);}
static bool ready(void *ctx,uint8_t dev){(void)ctx;(void)dev;return true;}
/** @brief Runs all checks; aborts via assert() on the first failure. */
int main(void){
    memory m;settings_store store;settings_value v,got;dimmer_snapshot state,decoded;
    fresh(&m);assert(settings_open(&store,io(&m))==STORE_EMPTY);
    defaults(&state);state.channels[0].on=true;state.channels[2].low_light=1200;assert(dimmer_storage_encode(&state,&v));
    assert(v.schema==2 && v.length==17 && v.data[0]==1u);
    {
        dimmer_snapshot common=state,back;
        settings_value compact;
        for(unsigned i=0;i<4;i++){common.channels[i].low_light=1200;common.channels[i].brightness+=(uint16_t)i;}
        assert(dimmer_storage_encode(&common,&compact) && compact.schema==3 && compact.length==11);
        assert(dimmer_storage_decode(&compact,&back) && back.channels[0].on);
        for(unsigned i=0;i<4;i++)assert(back.channels[i].brightness==3500+i && back.channels[i].low_light==1200);
        compact.data[9]=compact.data[10]=0;
        assert(!dimmer_storage_decode(&compact,&back));
    }
    assert(settings_put(&store,&v)==STORE_OK);
    unsigned writes=m.written;assert(settings_put(&store,&v)==STORE_OK && m.written==writes);
    assert(settings_open(&store,io(&m))==STORE_OK);assert(settings_get(&store,1,&got)==STORE_OK);assert(dimmer_storage_decode(&got,&decoded));
    assert(decoded.channels[0].on && decoded.channels[0].brightness==3500 && !decoded.channels[1].on && decoded.channels[2].low_light==1200);
    {   /* schema 1 (24 bytes, per channel on/brightness/low/boot_max) is still read; MAX becomes LAST */
        settings_value o={0};o.key=1;o.schema=1;o.length=24;
        for(unsigned i=0;i<4;i++){o.data[i*6]=(uint8_t)(i==1);o.data[i*6+5]=(uint8_t)(i==1);o.data[i*6+1]=0xAC;o.data[i*6+2]=0x0D;o.data[i*6+3]=0xF4;o.data[i*6+4]=0x01;}
        dimmer_snapshot b;assert(dimmer_storage_decode(&o,&b) && b.channels[1].on && !b.channels[0].on && b.channels[1].brightness==3500 && b.channels[3].low_light==500);
        settings_value bad=v;bad.data[0]=0x10;assert(!dimmer_storage_decode(&bad,&b));   /* upper on bits */
        bad=v;bad.length=16;assert(!dimmer_storage_decode(&bad,&b));
    }
    n2k_settings n={0};n.address=37;memcpy(n.description1,"cabinet",8);memcpy(n.description2,"dimmer",7);
    settings_value nv={0};nv.key=2;nv.schema=N2K_SETTINGS_SCHEMA;nv.length=N2K_SETTINGS_ENCODED_SIZE;
    assert(n2k_settings_encode(&n,nv.data,sizeof nv.data));assert(settings_put(&store,&nv)==STORE_OK);
    assert(settings_get(&store,1,&got)==STORE_OK && !memcmp(got.data,v.data,v.length));
    memory original=m;state.channels[0].brightness=7400;settings_value changed;assert(dimmer_storage_encode(&state,&changed));
    /* Every physical byte boundary, including the final commit marker. */
    for(int cut=0;cut<=257;cut++){
        m=original;m.remaining=cut;assert(settings_open(&store,io(&m))==STORE_OK);
        store_result saved=settings_put(&store,&changed);m.remaining=-1;
        assert(settings_open(&store,io(&m))==STORE_OK);assert(settings_get(&store,1,&got)==STORE_OK);
        assert(dimmer_storage_decode(&got,&decoded));assert(decoded.channels[0].brightness==(cut==257 ? 7400 : 3500));
        assert(saved==(cut==257 ? STORE_OK : STORE_IO_ERROR));
        assert(settings_get(&store,2,&got)==STORE_OK && !memcmp(got.data,nv.data,nv.length));
    }
    m=original;assert(settings_open(&store,io(&m))==STORE_OK);m.lost_ack=true;
    assert(settings_put(&store,&changed)==STORE_IO_ERROR);m.lost_ack=false;
    assert(settings_open(&store,io(&m))==STORE_OK);assert(settings_get(&store,1,&got)==STORE_OK);
    assert(dimmer_storage_decode(&got,&decoded) && decoded.channels[0].brightness==7400);
    writes=m.written;assert(settings_put(&store,&changed)==STORE_OK && writes==m.written);
    m=original;m.read_error=true;assert(settings_open(&store,io(&m))==STORE_IO_ERROR);writes=m.written;
    assert(settings_put(&store,&v)==STORE_NOT_READY && writes==m.written);
    /* Interrupted first commit (no marker anywhere) counts as empty and stays writable. */
    fresh(&m);m.bytes[0]=0;assert(settings_open(&store,io(&m))==STORE_EMPTY && store.writable);
    fresh(&m);m.bytes[511]=0;assert(settings_open(&store,io(&m))==STORE_EMPTY && store.writable);
    assert(settings_put(&store,&v)==STORE_OK && settings_open(&store,io(&m))==STORE_OK);
    /* A committed slot with broken content stays corrupt and read-only. */
    fresh(&m);m.bytes[0]=0;m.bytes[255]=0xa5;assert(settings_open(&store,io(&m))==STORE_CORRUPT && !store.writable);
    m=original;assert(settings_open(&store,io(&m))==STORE_OK);int slot=store.active_slot;
    m.bytes[slot*256+4]=2;put32(m.bytes+slot*256+248,settings_crc32(m.bytes+slot*256,248));
    assert(settings_open(&store,io(&m))==STORE_UNSUPPORTED && !store.writable);
    m=original;assert(settings_open(&store,io(&m))==STORE_OK);slot=store.active_slot;
    put32(m.bytes+slot*256+8,UINT32_MAX);put32(m.bytes+slot*256+248,settings_crc32(m.bytes+slot*256,248));
    /* Remove the other record so its unrelated generation cannot win. */
    m.bytes[(1-slot)*256+255]=0;assert(settings_open(&store,io(&m))==STORE_OK);
    assert(settings_put(&store,&changed)==STORE_OK && store.generation==0);assert(settings_open(&store,io(&m))==STORE_OK && store.generation==0);
    /* Unknown keys remain intact when a known client writes. */
    settings_value extra={0};extra.key=99;extra.schema=7;extra.length=12;memset(extra.data,0x55,12);
    assert(settings_put(&store,&extra)==STORE_OK);assert(settings_put(&store,&v)==STORE_OK);
    assert(settings_get(&store,99,&got)==STORE_OK && !memcmp(got.data,extra.data,12));
    extra.key=88;extra.length=192;assert(settings_put(&store,&extra)==STORE_FULL);
    /* Legacy migration retains source until replacement commit succeeds. */
    fresh(&m);memset(m.bytes,0,256);memcpy(m.bytes,"N2KS",4);m.bytes[4]=1;m.bytes[6]=134;
    put32(m.bytes+8,7);memcpy(m.bytes+12,nv.data,134);put32(m.bytes+146,settings_crc32(m.bytes,146));m.bytes[255]=0xa5;
    memory legacy=m;
    for(int cut=0;cut<=257;cut++){
        m=legacy;m.remaining=cut;assert(settings_open(&store,io(&m))==STORE_OK);
        (void)settings_put(&store,&v);m.remaining=-1;assert(settings_open(&store,io(&m))==STORE_OK);
        assert(settings_get(&store,2,&got)==STORE_OK);n2k_settings back;
        assert(n2k_settings_decode(&back,got.schema,got.data,got.length) && back.address==37);
        assert(!memcmp(m.bytes,legacy.bytes,256));
    }
    /* Startup LAST and pending ON survive the bring-up power guard. */
    dimmer d;bool blocked=true;dimmer_init(&d,fake_apply,&blocked);defaults(&state);state.channels[0].on=true;
    state.channels[2].on=true;state.channels[2].brightness=10000;
    assert(dimmer_restore(&d,&state));dimmer_restore_try(&d,0);
    assert(!d.channels[0].on && d.channels[0].restore_pending);dimmer_get_snapshot(&d,&decoded);
    assert(decoded.channels[0].on && decoded.channels[0].brightness==3500 && !decoded.channels[1].on);
    blocked=false;dimmer_restore_try(&d,100);
    /* LAST restores the stored brightness; nothing new to persist. */
    assert(d.channels[0].on && d.channels[0].brightness==3500 && d.channels[0].level==3500 && !d.channels[1].on);
    assert(d.channels[2].on && d.channels[2].level==10000 && d.channels[2].brightness==10000);
    assert(!dimmer_save_due(&d,20000));dimmer_get_snapshot(&d,&decoded);assert(decoded.channels[2].brightness==10000);
    assert(dimmer_set(&d,2,false,0,200)==DIMMER_OK && dimmer_set(&d,2,true,0,300)==DIMMER_INVALID);
    dimmer_buttons_poll(&d,4,400);dimmer_buttons_poll(&d,4,430);dimmer_buttons_poll(&d,0,500);dimmer_buttons_poll(&d,0,530);
    dimmer_buttons_poll(&d,0,900);assert(d.channels[2].on && d.channels[2].level==10000); /* click: LAST */
    assert(!dimmer_save_due(&d,10899) && dimmer_save_due(&d,10900));
    /* Explicit user level after a start becomes the new LAST. */
    dimmer_init(&d,fake_apply,&blocked);assert(dimmer_restore(&d,&state));dimmer_restore_try(&d,0);
    assert(d.channels[2].level==10000 && dimmer_set(&d,2,true,5000,50)==DIMMER_OK && d.channels[2].brightness==5000);
    assert(dimmer_save_due(&d,10050));
    blocked=true;dimmer_init(&d,fake_apply,&blocked);assert(dimmer_restore(&d,&state));
    assert(dimmer_set(&d,0,false,0,500)==DIMMER_OK && !d.channels[0].restore_pending);
    dimmer_get_snapshot(&d,&decoded);assert(!decoded.channels[0].on);
    assert(dimmer_configure(&d,0,750,600)==DIMMER_OK);
    assert(!dimmer_save_due(&d,10599) && dimmer_save_due(&d,10600));
    /* NMEA snapshot admission and revision ACK remain single-owner. */
    static n2k_node node;memset(&node,0,sizeof node);node.settings=n;node.settings_dirty=true;node.revision=7;
    uint8_t encoded[134];uint32_t rev;
    assert(!n2k_persist_snapshot(&node,encoded,sizeof encoded,&rev));node.state=N2K_READY;
    assert(n2k_persist_snapshot(&node,encoded,sizeof encoded,&rev) && rev==7);
    node.revision=8;n2k_settings_saved(&node,rev);assert(node.settings_dirty);
    n2k_settings_saved(&node,8);assert(!node.settings_dirty);
    n2k_settings before=n;encoded[0]=255;assert(!n2k_settings_decode(&n,1,encoded,134) && !memcmp(&n,&before,sizeof n));

    /* A NMEA commit before the 10s dimmer deadline must retain old dimmer data. */
    m=original;assert(settings_open(&store,io(&m))==STORE_OK);
    blocked=false;dimmer_init(&d,fake_apply,&blocked);
    assert(settings_get(&store,1,&got)==STORE_OK && dimmer_storage_decode(&got,&state));
    assert(dimmer_restore(&d,&state));dimmer_restore_try(&d,0);
    assert(dimmer_set(&d,0,true,8100,100)==DIMMER_OK && !dimmer_save_due(&d,1100));
    nv.data[0]=42;assert(settings_put(&store,&nv)==STORE_OK);
    assert(settings_get(&store,1,&got)==STORE_OK && dimmer_storage_decode(&got,&decoded) && decoded.channels[0].brightness==3500);
    assert(dimmer_save_due(&d,10100));dimmer_get_snapshot(&d,&state);assert(dimmer_storage_encode(&state,&v));
    assert(settings_put(&store,&v)==STORE_OK);dimmer_saved(&d,state.revision);
    assert(settings_open(&store,io(&m))==STORE_OK && settings_get(&store,1,&got)==STORE_OK);
    assert(dimmer_storage_decode(&got,&decoded) && decoded.channels[0].brightness==8100);
    got.data[0]=0x20;assert(!dimmer_storage_decode(&got,&decoded)); /* on bit above CH4 */
    dimmer_snapshot invalid=state;invalid.channels[3].low_light=0;assert(!dimmer_restore(&d,&invalid));
    /* A corrupted newest record falls back to the prior complete record. */
    slot=store.active_slot;m.bytes[slot*256+30]^=1;
    assert(settings_open(&store,io(&m))==STORE_OK && settings_get(&store,1,&got)==STORE_OK);
    assert(dimmer_storage_decode(&got,&decoded) && decoded.channels[0].brightness==3500);
    /* M24C04 accesses cross page and bank boundaries safely. */
    fresh(&m);n2k_m24c04 chip={0};chip.context=&m;chip.base_address=0x50;chip.read=page_read;chip.write=page_write;chip.ready=ready;
    uint8_t data[40],readback[40];memset(data,0x67,sizeof data);
    assert(n2k_m24c04_write(&chip,250,data,40));assert(n2k_m24c04_read(&chip,250,readback,40));assert(!memcmp(data,readback,40));
    /* settings_remove (factory reset): removes only the masked keys, power cut keeps the old slot */
    {
        settings_value a={0},b={0},c={0},r;
        a.key=1;a.schema=1;a.length=3;a.data[0]=11;b.key=2;b.schema=1;b.length=2;b.data[0]=22;c.key=4;c.schema=1;c.length=8;c.data[0]=44;
        fresh(&m);assert(settings_open(&store,io(&m))==STORE_EMPTY);
        assert(settings_put(&store,&a)==STORE_OK && settings_put(&store,&b)==STORE_OK && settings_put(&store,&c)==STORE_OK);
        unsigned written_before=m.written;assert(settings_remove(&store,1u<<3)==STORE_OK && m.written==written_before); /* key 3 not stored: no write */
        assert(settings_remove(&store,(1u<<1)|(1u<<4))==STORE_OK);
        assert(settings_open(&store,io(&m))==STORE_OK);
        assert(settings_get(&store,1,&r)==STORE_NOT_FOUND && settings_get(&store,4,&r)==STORE_NOT_FOUND);
        assert(settings_get(&store,2,&r)==STORE_OK && r.data[0]==22);
        assert(settings_put(&store,&a)==STORE_OK && settings_get(&store,1,&r)==STORE_OK); /* slot reusable */
        for(int cut=0;cut<300;cut++){
            fresh(&m);assert(settings_open(&store,io(&m))==STORE_EMPTY);
            assert(settings_put(&store,&a)==STORE_OK && settings_put(&store,&b)==STORE_OK);
            m.remaining=cut;store_result rr=settings_remove(&store,1u<<1);m.remaining=-1;
            assert(settings_open(&store,io(&m))==STORE_OK && settings_get(&store,2,&r)==STORE_OK);
            bool gone=settings_get(&store,1,&r)==STORE_NOT_FOUND;
            assert(rr!=STORE_OK || gone);
            if(!gone)assert(r.data[0]==11);
        }
    }
    {
        memory e; fresh(&e); settings_store st;
        assert(settings_open(&st,io(&e))==STORE_EMPTY);
        static const uint8_t lengths[4]={17,134,50,8};
        settings_value cfg={0},back;
        for(uint8_t i=0;i<4;i++){
            cfg.key=(uint8_t)(i+1);cfg.length=lengths[i];cfg.schema=1;
            assert(settings_put(&st,&cfg)==STORE_OK);
        }
        cfg.schema=2;cfg.length=16;memset(cfg.data,0x73,16);
        assert(settings_put(&st,&cfg)==STORE_OK);
        assert(settings_open(&st,io(&e))==STORE_OK && st.refresh_backup);
        assert(settings_refresh(&st)==STORE_OK);
        assert(settings_open(&st,io(&e))==STORE_OK && !st.refresh_backup);
        assert(settings_get(&st,4,&back)==STORE_OK && back.schema==2 && !memcmp(back.data,cfg.data,16));
    }
    {   /* Full slot: dimmer 17 + NMEA 134 + outputs 50 + BLE 8 bytes (225 of 232 with TLV headers) fit, 8 more bytes do not. */
        memory full;fresh(&full);settings_store fs;assert(settings_open(&fs,io(&full))==STORE_EMPTY);
        static const uint8_t len[4]={17,134,50,8};settings_value r;
        for(uint8_t k=1;k<=4;k++){memset(&r,0,sizeof r);r.key=k;r.schema=1;r.length=len[k-1];memset(r.data,k,r.length);assert(settings_put(&fs,&r)==STORE_OK);}
        assert(settings_open(&fs,io(&full))==STORE_OK && settings_get(&fs,3,&r)==STORE_OK && r.length==50 && r.data[49]==3);
        memset(&r,0,sizeof r);r.key=3;r.schema=1;r.length=58;assert(settings_put(&fs,&r)!=STORE_OK);
        r.length=57;assert(settings_put(&fs,&r)==STORE_OK);    /* the 7 free bytes */
    }
    puts("PASS: shared records, 516 power-cut cases, migration, revision ACK, start policy and EEPROM addressing");return 0;
}
