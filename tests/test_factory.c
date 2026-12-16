/**
 * @file test_factory.c
 * @brief Host test of ble_security.c (PIN record), factory_reset.c (levels, power-on button)
 *        and status_led.h (heartbeat pattern).
 */
#include "ble_security.h"
#include "pin_crypto.h"
#include "factory_reset.h"
#include "output_config.h"
#include "status_led.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/** @brief PIN record: defaults, validation, round trip, rejected content. */
static store_result fail_write(const settings_value *v) { (void)v; return STORE_IO_ERROR; }
static store_result good_write(const settings_value *v) { assert(v->schema==2 && v->length==16); return STORE_OK; }
static void test_security(void) {
    ble_security s, d;
    settings_value v;
    uint8_t key[16]={1};
    ble_security_init(key);
    ble_security_default(&s);
    assert(!strcmp(s.pin,"123456") && s.secflags==BLE_SECFLAGS_STATIC_PIN && ble_security_pin_is_default(&s));
    assert(ble_security_pin_valid("000000",6) && ble_security_pin_valid("987654",6));
    assert(!ble_security_pin_valid("12345",5) && !ble_security_pin_valid("1234567",7) && !ble_security_pin_valid("12a456",6) && !ble_security_pin_valid(NULL,6));
    memcpy(s.pin,"424242",6); s.secflags=0;
    assert(ble_security_encode(&s,&v) && v.key==SETTINGS_KEY_BLE && v.length==16 && memcmp(v.data,s.pin,6));
    assert(ble_security_decode(&v,&d) && !strcmp(d.pin,"424242") && d.secflags==0 && !ble_security_pin_is_default(&d));
    settings_value bad=v; bad.data[2]^=1; assert(!ble_security_decode(&bad,&d));
    bad=v; bad.data[6]^=1; assert(!ble_security_decode(&bad,&d));
    bad=v; bad.data[7]^=1; assert(!ble_security_decode(&bad,&d));
    bad=v; bad.length=7; assert(!ble_security_decode(&bad,&d));
    bad=v; bad.key=3; assert(!ble_security_decode(&bad,&d));
    assert(!ble_security_load(STORE_IO_ERROR,&v,&d) && !strcmp(d.pin,"424242"));
    assert(!ble_security_load(STORE_NOT_READY,&v,&d) && !ble_security_load(STORE_CORRUPT,&v,&d));
    assert(!ble_security_load(STORE_OK,&bad,&d) && !strcmp(d.pin,"424242"));
    ble_security next;
    assert(ble_security_load(STORE_EMPTY,NULL,&next) && next.unbond_pending);
    assert(ble_security_load(STORE_NOT_FOUND,NULL,&next) && next.unbond_pending);
    assert(ble_security_commit(&d,&next,fail_write)==STORE_IO_ERROR && !strcmp(d.pin,"424242"));
    assert(ble_security_commit(&d,&next,good_write)==STORE_OK && d.unbond_pending);
    assert(ble_security_encode(&d,&v) && ble_security_load(STORE_OK,&v,&d) && d.unbond_pending);
    next.unbond_pending=false;
    assert(ble_security_commit(&d,&next,fail_write)==STORE_IO_ERROR && d.unbond_pending);
    s.secflags=10; assert(!ble_security_encode(&s,&v));
    s.secflags=5; memcpy(s.pin,"12345",6); assert(!ble_security_encode(&s,&v));
}
/** @brief Keys per level (A: all but output, B: N2K + BLE, C: all). */
static void test_levels(void) {
    uint32_t b=(1u<<SETTINGS_KEY_N2K)|(1u<<SETTINGS_KEY_BLE);
    assert(factory_reset_keys(FACTORY_COMM)==b);
    assert(factory_reset_keys(FACTORY_SETTINGS)==(b|(1u<<SETTINGS_KEY_DIMMER)));
    assert(factory_reset_keys(FACTORY_ALL)==(b|(1u<<SETTINGS_KEY_DIMMER)|(1u<<SETTINGS_KEY_OUTPUT)));
    assert(!(factory_reset_keys(FACTORY_SETTINGS)&(1u<<SETTINGS_KEY_OUTPUT)));
    assert(factory_reset_keys(FACTORY_NONE)==0 && factory_reset_keys((factory_level)7)==0);
}
/** @brief Power-on button: hold 10 s fires once, early release aborts, not pressed at start never fires. */
static void test_button(void) {
    factory_button b; bool hide, led;
    factory_button_start(&b,false,0);
    for(uint32_t t=0;t<20000;t+=10) assert(!factory_button_poll(&b,true,t,&hide,&led) && !hide && !led);
    factory_button_start(&b,true,100);
    unsigned fired=0, blinks=0;
    for(uint32_t t=100;t<=20100;t+=10) {
        if(factory_button_poll(&b,true,t,&hide,&led)) { fired++; assert(t>=100+FACTORY_BUTTON_HOLD_MS); }
        assert(hide); /* hidden from the dimmer until released */
        if(led) { blinks++; assert(t-100>=FACTORY_BUTTON_BLINK_MS && t-100<FACTORY_BUTTON_HOLD_MS); }
    }
    assert(fired==1 && blinks>0);
    assert(!factory_button_poll(&b,false,20110,&hide,&led) && !hide);
    assert(!factory_button_poll(&b,true,30000,&hide,&led) && !hide); /* pressed again later: normal button */
    factory_button_start(&b,true,0);
    assert(!factory_button_poll(&b,true,5000,&hide,&led) && hide);
    assert(!factory_button_poll(&b,false,5010,&hide,&led) && !hide);
    for(uint32_t t=5020;t<20000;t+=10) assert(!factory_button_poll(&b,true,t,&hide,&led));
    assert(!factory_button_poll(NULL,true,0,&hide,&led) && !hide && !led);
}
/** @brief Heartbeat: not connected 100/1900 ms, connected 800/200 ms, also across the 32-bit wrap. */
static void test_heartbeat(void) {
    unsigned on=0;
    for(uint32_t t=0;t<2000;t++) on+=status_led_heartbeat(false,t);
    assert(on==100 && status_led_heartbeat(false,0) && status_led_heartbeat(false,99) && !status_led_heartbeat(false,100) && !status_led_heartbeat(false,1999));
    on=0;
    for(uint32_t t=0;t<1000;t++) on+=status_led_heartbeat(true,t);
    assert(on==800 && status_led_heartbeat(true,799) && !status_led_heartbeat(true,800) && !status_led_heartbeat(true,999) && status_led_heartbeat(true,1000));
    /* Wrap: 2^32 is not a multiple of the periods; one shortened cycle is acceptable, no stuck LED. */
    unsigned edges=0; bool last=status_led_heartbeat(true,UINT32_MAX-5000u);
    for(uint32_t t=UINT32_MAX-5000u;t!=5000u;t++){bool s=status_led_heartbeat(true,t); edges+=s!=last; last=s;}
    assert(edges>=18);
}
/** @brief Runs all checks. */
static void test_vault(void) {
    /* Independent Python cryptography AES-KWP vectors, uid=00..0b, key=00..0f. */
    uint8_t page[48], uid[12], plain[8];
    const uint8_t wrapped[16]={0x5d,0xe7,0x05,0x6d,0x5d,0x63,0x54,0x60,0x3d,0x14,0x81,0x15,0x51,0xe1,0xea,0x89};
    const uint8_t expected[16]={0x12,0x7a,0x6c,0x82,0x46,0xdc,0xce,0xa3,0xac,0x96,0x6c,0xe7,0x67,0x27,0xa3,0x86};
    pin_mail m;
    memset(page,0xff,sizeof page);
    for(unsigned i=0;i<12;i++) uid[i]=(uint8_t)i;
    assert(pin_prepare(page,uid,&m) && m.state==PIN_EMPTY && m.factory==UINT32_MAX);
    memcpy(page,"CPK1",4);
    memcpy(page+4,uid,12);
    for(unsigned i=0;i<16;i++) page[16+i]=(uint8_t)i;
    memcpy(page+32,wrapped,16);
    uint8_t extra[16]={0x0e,0x71,0x63,0x36,0xaf,0x4c,0xf8,0x3a,0xe6,0x09,0x44,0x8e,0xb4,0x54,0xbf,0xb2};
    assert(pin_resolve(page,extra,uid,&m) && m.factory==123456);
    assert(pin_unwrap(m.kek,expected,plain));
    extra[0]^=1;
    assert(!pin_resolve(page,extra,uid,&m));
    memset(extra,0xff,sizeof extra);
    assert(pin_resolve(page,extra,uid,&m) && m.factory==123);
    assert(pin_prepare(page,uid,&m) && m.state==PIN_READY && m.factory==123);
    assert(pin_unwrap(m.kek,expected,plain) && !memcmp(plain,"000123\x05\x01",8));
    ble_security_init(m.kek);
    settings_value legacy={0},encrypted={0};
    legacy.key=SETTINGS_KEY_BLE;legacy.schema=1;legacy.length=8;
    memcpy(legacy.data,plain,8);
    ble_security s;
    assert(ble_security_decode(&legacy,&s) && ble_security_encode(&s,&encrypted));
    assert(encrypted.length==16 && !memcmp(encrypted.data,expected,16));
    for(unsigned i=0;i<16;i++){
        encrypted.data[i]^=1;
        assert(!ble_security_load(STORE_OK,&encrypted,&s));
        encrypted.data[i]^=1;
    }
    for(unsigned i=0;i<48;i++){
        page[i]^=1;
        assert(!pin_prepare(page,uid,&m));
        page[i]^=1;
    }
    assert(ble_security_load(STORE_EMPTY,NULL,&s) && !strcmp(s.pin,"123456"));
}

int main(void) {
    test_vault();
    test_security(); test_levels(); test_button(); test_heartbeat();
    puts("PASS: BLE security record, factory reset levels, power-on reset button, heartbeat LED");
    return 0;
}
