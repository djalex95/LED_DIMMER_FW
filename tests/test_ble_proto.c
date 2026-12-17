/**
 * @file test_ble_proto.c
 * @brief Host test: Proteus frame codec, serial number/name and the BLE app protocol.
 */
#include "ble_proto.h"
#include "adc_trace.h"
#include "pwm_curve.h"
#include "proteus.h"
#include "device_id.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------------ fake owner */
static dimmer d;
static uint32_t now;
static uint32_t released_mask=1u;   /* CH1 released, others answer ON with NOT_READY */
static bool force_busy;
static uint16_t current[DIMMER_CHANNELS]={1234,BLE_CURRENT_UNKNOWN,BLE_CURRENT_UNKNOWN,BLE_CURRENT_UNKNOWN};
static ble_device_status dev={BLE_ST_N2K_CLAIMED,0,12000,12100,0,40};
static unsigned unlocked_ch=99;
static uint32_t enabled_mask=15u;
static uint32_t linear_mask;
static uint16_t pwm_hz=1000;
static uint32_t on_off_mask; static bool start_off; static char ch_names[DIMMER_CHANNELS][OUTPUT_NAME_MAX+1u];

static dimmer_result apply(void *ctx, unsigned ch, bool on, uint16_t level) {
    (void)ctx; (void)level;
    return on && !((released_mask>>ch&enabled_mask>>ch)&1u) ? DIMMER_NOT_READY : DIMMER_OK;
}
static dimmer_result execute(void *ctx, const dimmer_command *c, bool *busy) {
    (void)ctx;
    if(force_busy) { *busy=true; return DIMMER_NOT_READY; }
    switch(c->kind) {
    case DIMMER_CMD_SET: return dimmer_set(&d,c->channel,c->on,c->brightness,now);
    case DIMMER_CMD_RESET_FAULT: return dimmer_reset_fault(&d,c->channel);
    case DIMMER_CMD_PWM: pwm_hz=c->pwm_hz; return DIMMER_OK;
    case DIMMER_CMD_START: start_off=c->start_off; return DIMMER_OK;
    case DIMMER_CMD_NAME: memcpy(ch_names[c->channel],c->name,c->name_length); ch_names[c->channel][c->name_length]=0; return DIMMER_OK;
    default: return dimmer_configure(&d,c->channel,c->low_light,now);
    }
}
static void state(void *ctx, dimmer_channel out[DIMMER_CHANNELS]) { (void)ctx; memcpy(out,d.channels,sizeof d.channels); }
static uint32_t released(void *ctx) { (void)ctx; return released_mask; }
static bool current_ma(void *ctx, unsigned ch, uint16_t *mean, uint16_t *peak) {
    (void)ctx; if(current[ch]==BLE_CURRENT_UNKNOWN) return false;
    *mean=current[ch]; *peak=(uint16_t)(current[ch]*2u); return true;
}
static ble_status unlock(void *ctx, unsigned ch) { (void)ctx; unlocked_ch=ch; released_mask|=1u<<ch; return BLE_OK; }
static uint16_t trip[DIMMER_CHANNELS]={5000,5000,5000,5000};
static char name[25]="LED-Dimmer-3FA9C21B";
static ble_n2k_info n2k={40,40,0,0,2,0x8123456789ABCDEFull,2042,0x12345u};
static uint8_t set_n2k_args[3];
static void output_cfg(void *ctx, output_config *o) {
    (void)ctx; memcpy(o->trip_ma,trip,sizeof trip); o->enabled=(uint8_t)enabled_mask; o->linear=(uint8_t)linear_mask; o->pwm_hz=pwm_hz;
    o->on_off=(uint8_t)on_off_mask; o->start_off=start_off; memcpy(o->names,ch_names,sizeof ch_names);
}
static ble_status set_config(void *ctx, unsigned ch, bool en, bool lin, bool onoff, uint16_t low, uint16_t t) {
    (void)ctx; on_off_mask=onoff ? on_off_mask|(1u<<ch) : on_off_mask&~(1u<<ch);
    dimmer_result r=dimmer_configure(&d,ch,low,now);
    if(r!=DIMMER_OK) return (ble_status)r;
    trip[ch]=t; enabled_mask=en ? enabled_mask|(1u<<ch) : enabled_mask&~(1u<<ch);
    linear_mask=lin ? linear_mask|(1u<<ch) : linear_mask&~(1u<<ch);
    return BLE_OK;
}
static bool get_name(void *ctx, char out[25]) { (void)ctx; memcpy(out,name,sizeof name); return true; }
static ble_status set_name(void *ctx, const char *n, unsigned len) { (void)ctx; memcpy(name,n,len); name[len]=0; return BLE_OK; }
static bool get_n2k(void *ctx, ble_n2k_info *out) { (void)ctx; *out=n2k; return true; }
static ble_status set_n2k(void *ctx, uint8_t a, uint8_t di, uint8_t si) { (void)ctx; set_n2k_args[0]=a; set_n2k_args[1]=di; set_n2k_args[2]=si; return BLE_OK; }
static size_t update_calls;
static ble_status update(void *ctx, const uint8_t *req, size_t len, uint8_t *reply, size_t max, size_t *reply_len) {
    (void)ctx; update_calls++;
    if(req[0]!=0xFA) return BLE_INVALID;
    size_t n=req[3]==1 ? 26u : 8u;
    assert(max>=n && len>=8);
    memcpy(reply,req,5); reply[3]|=0x80; memset(reply+5,0,n-5);
    *reply_len=n; return BLE_OK;
}
static char pin_set[7]; static uint8_t reset_level;
static ble_status set_pin(void *ctx, const char pin[6]) { (void)ctx; memcpy(pin_set,pin,6); pin_set[6]=0; return BLE_OK; }
static ble_status factory(void *ctx, uint8_t level) { (void)ctx; reset_level=level; return BLE_OK; }
static void security(void *ctx, uint8_t *sf, uint8_t *bonds, bool *def) { (void)ctx; *sf=5; *bonds=2; *def=true; }
static void status(void *ctx, ble_device_status *s) { (void)ctx; *s=dev; s->uptime_s=now/1000u; }

static ble_proto p;
static uint8_t resp[256];

static size_t req(size_t max, const uint8_t *q, size_t n) { return ble_proto_handle(&p,q,n,resp,max,now); }
static uint16_t get16(const uint8_t *b) { return (uint16_t)(b[0]|b[1]<<8); }
static uint32_t get32(const uint8_t *b) { return (uint32_t)b[0]|(uint32_t)b[1]<<8|(uint32_t)b[2]<<16|(uint32_t)b[3]<<24; }

/* ------------------------------------------------------------------ tests */
static void test_codec(void) {
    uint8_t f[32]; uint8_t data[3]={0x00,0xAB,0xCD};
    size_t n=proteus_encode(PROTEUS_CMD_DATA_REQ,data,3,f,sizeof f);
    assert(n==8 && f[0]==0x02 && f[1]==0x04 && f[2]==3 && f[3]==0);
    uint8_t cs=0; for(size_t i=0;i<7;i++) cs^=f[i];
    assert(f[7]==cs);
    /* GETSTATE_REQ as documented in DEBUG_UART.md: 02 01 00 00 03 */
    n=proteus_encode(PROTEUS_CMD_GETSTATE_REQ,NULL,0,f,sizeof f);
    assert(n==5 && f[4]==0x03);
    assert(proteus_encode(0x04,data,3,f,7)==0); /* does not fit */
    proteus_decoder dec; memset(&dec,0,sizeof dec);
    /* garbage, then a frame, then a frame with a bad checksum, then a good one again */
    const uint8_t stream[]={0x55,0x00,0x02,0x84,0x04,0x00,0x00,0xC5,0x01,0x02,0x00, 0x02,0x81,0x01,0x00,0x01,0x00, 0x02,0x81,0x01,0x00,0x01,0x83};
    /* fix the first frame's checksum */
    uint8_t s[sizeof stream]; memcpy(s,stream,sizeof s);
    cs=0; for(unsigned i=2;i<10;i++) cs^=s[i];
    s[10]=cs;
    unsigned frames=0;
    for(unsigned i=0;i<sizeof s;i++) if(proteus_decoder_feed(&dec,s[i])) {
        frames++;
        if(frames==1) assert(dec.frame.cmd==0x84 && dec.frame.length==4 && dec.frame.payload[2]==0x01 && dec.frame.payload[3]==0x02);
        if(frames==2) assert(dec.frame.cmd==0x81 && dec.frame.length==1 && dec.frame.payload[0]==0x01);
    }
    assert(frames==2 && dec.errors==1);
    /* length above the limit is dropped */
    const uint8_t big[]={0x02,0x84,0xFF,0x7F};
    for(unsigned i=0;i<sizeof big;i++) assert(!proteus_decoder_feed(&dec,big[i]));
    assert(dec.errors==2 && dec.pos==0);
}
static void test_device_id(void) {
    /* CRC-32 of the bytes 00 01 02 .. 0B (UID words little endian) */
    const uint32_t uid[3]={0x03020100u,0x07060504u,0x0B0A0908u};
    const uint8_t bytes[12]={0,1,2,3,4,5,6,7,8,9,10,11};
    uint32_t c=0xFFFFFFFFu;
    for(unsigned i=0;i<12;i++) { c^=bytes[i]; for(unsigned k=0;k<8;k++) c=(c>>1)^((0u-(c&1u))&0xEDB88320u); }
    assert(device_serial(uid)==~c);
    char sn[9]; device_serial_text(0x3FA9C21Bu,sn); assert(!strcmp(sn,"3FA9C21B"));
    char dflt[DEVICE_NAME_MAX+1]; device_default_name(0x0000ABCDu,dflt); assert(!strcmp(dflt,"LED-Dimmer-0000ABCD"));
    assert(device_name_valid(dflt,(unsigned)strlen(dflt)));
    assert(!device_name_valid("",0) && !device_name_valid(" a",2) && !device_name_valid("a ",2));
    assert(!device_name_valid("123456789012345678901234X",25) && device_name_valid("123456789012345678901234",24));
    assert(!device_name_valid("a\tb",3) && !device_name_valid("\xC3\xA4",2));
    assert(device_n2k_unique(0xFFFFFFFFu)==0x1FFFFFu);
}
static void setup(void) {
    dimmer_init(&d,apply,NULL); now=1000; released_mask=1u; enabled_mask=15u; force_busy=false;
    ble_proto_ops ops={NULL,execute,state,released,current_ma,unlock,output_cfg,set_config,get_name,set_name,get_n2k,set_n2k,status,update,set_pin,factory,security,trace_request};
    ble_info info={0x00000200u,0x00010100u,0x3FA9C21Bu,BLE_CAP_BRINGUP_LOCK};
    ble_proto_init(&p,&ops,&info);
    ble_proto_connected(&p,now);
}
static void test_requests(void) {
    setup();
    /* ignored: too short, response bit, event range */
    const uint8_t one[]={0x01}; assert(req(19,one,1)==0);
    const uint8_t rsp[]={0x81,0x00}; assert(req(19,rsp,2)==0);
    const uint8_t evt[]={0x41,0x00}; assert(req(19,evt,2)==0);
    /* GET_INFO fits the default payload of 19 bytes */
    const uint8_t info[]={0x01,0x07};
    assert(req(19,info,2)==19 && resp[0]==0x81 && resp[1]==0x07 && resp[2]==BLE_OK && resp[3]==BLE_PROTO_VERSION);
    assert(get32(resp+4)==0x200 && get32(resp+8)==0x10100 && get32(resp+12)==0x3FA9C21Bu && resp[16]==4 && get16(resp+17)==BLE_CAP_BRINGUP_LOCK);
    const uint8_t info_bad[]={0x01,0x07,0x00}; assert(req(19,info_bad,3)==3 && resp[2]==BLE_BAD_LENGTH);
    /* unknown op */
    const uint8_t unk[]={0x3F,0x09}; assert(req(19,unk,2)==3 && resp[0]==0xBF && resp[1]==0x09 && resp[2]==BLE_UNKNOWN_OP);
    /* GET_STATUS */
    now=65000;
    const uint8_t st[]={0x02,0x01}; assert(req(19,st,2)==15 && resp[2]==BLE_OK);
    assert(get16(resp+3)==BLE_ST_N2K_CLAIMED && get32(resp+5)==65 && get16(resp+9)==12000 && get16(resp+11)==12100 && resp[13]==0 && resp[14]==40);
    /* GET_CHANNEL: defaults (off, LAST 100 %, low-light 5 %), CH1 released with current */
    const uint8_t ch1[]={0x03,0x02,0x00}; assert(req(19,ch1,3)==16 && resp[2]==BLE_OK);
    assert(resp[3]==0 && resp[4]==(BLE_CH_RELEASED|BLE_CH_ENABLED|BLE_CH_CURRENT_VALID));
    assert(get16(resp+5)==0 && get16(resp+7)==10000 && get16(resp+9)==500 && resp[11]==0 && get16(resp+12)==1234 && get16(resp+14)==2468);
    const uint8_t ch5[]={0x03,0x02,0x04}; assert(req(19,ch5,3)==3 && resp[2]==BLE_INVALID);
    /* GET_CHANNELS needs 55 bytes */
    const uint8_t all[]={0x04,0x03};
    assert(req(19,all,2)==3 && resp[2]==BLE_TOO_LONG);
    assert(req(244,all,2)==55 && resp[2]==BLE_OK && resp[3+13]==1 && resp[3+39]==3 && get16(resp+3+13+9)==BLE_CURRENT_UNKNOWN && !(resp[3+13+1]&BLE_CH_CURRENT_VALID));
}
static void test_control(void) {
    setup();
    /* SET_CHANNEL CH1 on 42.50 % */
    const uint8_t on[]={0x10,0x10,0x00,0x01,0x9A,0x10}; /* 0x109A = 4250 */
    assert(req(19,on,6)==16 && resp[0]==0x90 && resp[2]==BLE_OK);
    assert((resp[4]&BLE_CH_ON) && get16(resp+5)==4250 && get16(resp+7)==4250);
    /* off keeps LAST, level in the request is ignored */
    const uint8_t off[]={0x10,0x11,0x00,0x00,0x00,0x00};
    assert(req(19,off,6)==16 && resp[2]==BLE_OK && !(resp[4]&BLE_CH_ON) && get16(resp+5)==0 && get16(resp+7)==4250);
    /* on with level 0 = LAST */
    const uint8_t last[]={0x10,0x12,0x00,0x01,0x00,0x00};
    assert(req(19,last,6)==16 && resp[2]==BLE_OK && (resp[4]&BLE_CH_ON) && get16(resp+5)==4250);
    /* CH2 not released: NOT_READY */
    const uint8_t ch2[]={0x10,0x13,0x01,0x01,0x10,0x27};
    assert(req(19,ch2,6)==16 && resp[2]==BLE_NOT_READY && !(resp[4]&BLE_CH_ON));
    /* range checks */
    const uint8_t low[]={0x10,0x14,0x00,0x01,0x63,0x00};   /* 0.99 % */
    assert(req(19,low,6)==16 && resp[2]==BLE_INVALID);
    const uint8_t high[]={0x10,0x14,0x00,0x01,0x11,0x27};  /* 100.01 % */
    assert(req(19,high,6)==16 && resp[2]==BLE_INVALID);
    const uint8_t badon[]={0x10,0x14,0x00,0x02,0x10,0x27};
    assert(req(19,badon,6)==3 && resp[2]==BLE_INVALID);
    const uint8_t badlen[]={0x10,0x14,0x00,0x01,0x10};
    assert(req(19,badlen,5)==3 && resp[2]==BLE_BAD_LENGTH);
    /* response without record if the link is too small for it */
    assert(req(3,last,6)==3 && resp[2]==BLE_OK);
    /* busy */
    force_busy=true;
    assert(req(19,last,6)==16 && resp[2]==BLE_BUSY);
    force_busy=false;
    /* SET_ALL on 100 %: CH2..CH4 fail */
    const uint8_t allon[]={0x11,0x20,0x01,0x10,0x27};
    assert(req(19,allon,5)==4 && resp[2]==BLE_NOT_READY && resp[3]==0x0E);
    const uint8_t alloff[]={0x11,0x21,0x00,0x00,0x00};
    assert(req(19,alloff,5)==4 && resp[2]==BLE_OK && resp[3]==0);
    /* RESET_FAULT: trip CH1, reset, ON works */
    dimmer_trip(&d,0,DIMMER_FAULT_OVERCURRENT,now);
    const uint8_t rf[]={0x12,0x22,0x00}; assert(req(19,rf,3)==3 && resp[2]==BLE_OK);
    assert(req(19,on,6)==16 && resp[2]==BLE_OK && resp[11]==0);
    /* Two steps: the first ON after a trip only clears the fault (LOCKED, stays off), the second switches on */
    const uint8_t off1[]={0x10,0x25,0x00,0x00,0x00,0x00}; assert(req(19,off1,6)==16 && resp[2]==BLE_OK);
    dimmer_trip(&d,0,DIMMER_FAULT_OVERCURRENT,now);
    assert(req(19,on,6)==16 && resp[2]==BLE_LOCKED && resp[11]==0 && !(resp[4]&BLE_CH_ON));
    assert(req(19,on,6)==16 && resp[2]==BLE_OK && (resp[4]&BLE_CH_ON));
    /* UNLOCK releases CH2, then it switches on */
    const uint8_t ul[]={0x13,0x23,0x01}; assert(req(19,ul,3)==3 && resp[2]==BLE_OK && unlocked_ch==1);
    const uint8_t ul5[]={0x13,0x24,0x04}; assert(req(19,ul5,3)==3 && resp[2]==BLE_INVALID);
    assert(req(19,ch2,6)==16 && resp[2]==BLE_OK && (resp[4]&BLE_CH_ON) && (resp[4]&BLE_CH_RELEASED));
}
static void test_events(void) {
    setup();
    uint8_t e[64];
    assert(ble_proto_poll_event(&p,e,19,now)==0);
    /* current changes alone never cause an event */
    current[0]=999; assert(ble_proto_poll_event(&p,e,19,now)==0);
    /* a state change gives one channel event with the current */
    assert(dimmer_set(&d,0,true,5000,now)==DIMMER_OK);
    assert(ble_proto_poll_event(&p,e,19,now)==15 && e[0]==BLE_EVT_CHANNEL && e[1]==0 && e[2]==0 && (e[3]&BLE_CH_ON) && get16(e+4)==5000 && get16(e+11)==999 && get16(e+13)==1998);
    assert(ble_proto_poll_event(&p,e,19,now)==0);
    /* status change: fault flag */
    dimmer_trip(&d,0,DIMMER_FAULT_OVERCURRENT,now);
    assert(ble_proto_poll_event(&p,e,19,now)==15 && e[0]==BLE_EVT_CHANNEL && e[1]==1 && e[10]==DIMMER_FAULT_OVERCURRENT);
    assert(ble_proto_poll_event(&p,e,19,now)==14 && e[0]==BLE_EVT_STATUS && e[1]==2 && (get16(e+2)&BLE_ST_FAULT));
    assert(ble_proto_poll_event(&p,e,19,now)==0);
    /* uptime alone is no change */
    now+=5000; assert(ble_proto_poll_event(&p,e,19,now)==0);
    /* SUBSCRIBE: range, then one round of 4 events at once and after each interval */
    const uint8_t bad[]={0x05,0x30,100,0}; assert(req(19,bad,4)==3 && resp[2]==BLE_INVALID);
    const uint8_t sub[]={0x05,0x31,0xF4,0x01}; /* 500 ms */
    assert(req(19,sub,4)==3 && resp[2]==BLE_OK);
    for(unsigned i=0;i<4;i++) { assert(ble_proto_poll_event(&p,e,19,now)==15 && e[0]==BLE_EVT_CHANNEL && e[2]==i); }
    assert(ble_proto_poll_event(&p,e,19,now)==0);
    now+=499; assert(ble_proto_poll_event(&p,e,19,now)==0);
    now+=1; assert(ble_proto_poll_event(&p,e,19,now)==15 && e[2]==0);
    const uint8_t unsub[]={0x05,0x32,0,0}; assert(req(19,unsub,4)==3 && resp[2]==BLE_OK);
    now+=1000; assert(ble_proto_poll_event(&p,e,19,now)==0);
    /* reconnect: live off, baseline = current state */
    assert(req(19,sub,4)==3);
    ble_proto_connected(&p,now);
    assert(ble_proto_poll_event(&p,e,19,now)==0);
    assert(ble_proto_poll_event(&p,e,14,now)==0); /* link too small: nothing */
}
static void test_config(void) {
    setup();
    const uint8_t gc[]={0x20,0x40,0x02};
    assert(req(19,gc,3)==9 && resp[0]==0xA0 && resp[2]==BLE_OK && resp[3]==2 && resp[4]==BLE_CFG_ENABLED && get16(resp+5)==500 && get16(resp+7)==5000);
    /* CH3: disabled, low-light 10 %, trip 2.5 A; bit 1 (former start MAX) is refused */
    const uint8_t sc[]={0x21,0x41,0x02,0x00,0xE8,0x03,0xC4,0x09};
    assert(req(19,sc,8)==9 && resp[2]==BLE_OK && resp[4]==0 && get16(resp+5)==1000 && get16(resp+7)==2500);
    assert(trip[2]==2500 && enabled_mask==0x0B && d.channels[2].low_light==1000);
    for(unsigned i=0;i<4;i++)assert(d.channels[i].low_light==1000);
    const uint8_t smax[]={0x21,0x41,0x02,0x02,0xE8,0x03,0xC4,0x09}; assert(req(19,smax,8)==3 && resp[2]==BLE_INVALID);
    /* linear curve flag */
    const uint8_t sl[]={0x21,0x44,0x01,BLE_CFG_ENABLED|BLE_CFG_LINEAR,0xF4,0x01,0x88,0x13};
    assert(req(19,sl,8)==9 && resp[2]==BLE_OK && resp[4]==(BLE_CFG_ENABLED|BLE_CFG_LINEAR) && linear_mask==2u);
    const uint8_t bf[]={0x21,0x45,0x01,0x10,0xF4,0x01,0x88,0x13}; assert(req(19,bf,8)==3 && resp[2]==BLE_INVALID); /* unknown flag */
    /* on/off function */
    const uint8_t so[]={0x21,0x4B,0x01,BLE_CFG_ENABLED|BLE_CFG_ON_OFF,0xF4,0x01,0x88,0x13};
    assert(req(19,so,8)==9 && resp[2]==BLE_OK && resp[4]==(BLE_CFG_ENABLED|BLE_CFG_ON_OFF) && on_off_mask==2u);
    on_off_mask=0;
    /* hardware trip current: highest channel + 1 A, 2.5..9.5 A, not settable */
    const uint8_t gh[]={0x2B,0x4D}; assert(req(19,gh,2)==5 && resp[0]==0xAB && resp[2]==BLE_OK && get16(resp+3)==6000);
    const uint8_t th[]={0x21,0x4C,0x01,BLE_CFG_ENABLED,0xF4,0x01,0x1C,0x25}; assert(req(19,th,8)==3 && resp[2]==BLE_INVALID);
    assert(req(19,gh,2)==5 && get16(resp+3)==6000);                                                  /* unchanged */
    trip[1]=5000; assert(req(19,gh,2)==5 && get16(resp+3)==6000);
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) trip[i]=500;
    assert(req(19,gh,2)==5 && get16(resp+3)==2500);                                                  /* at least 2.5 A */
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) trip[i]=5000;
    trip[2]=2500;
    const uint8_t sh[]={0x2C,0x4E,0x1C,0x25}; assert(req(19,sh,4)==3 && resp[2]==BLE_NOT_SUPPORTED);
    /* start option of all channels */
    const uint8_t gs[]={0x2D,0x52}; assert(req(19,gs,2)==4 && resp[0]==0xAD && resp[2]==BLE_OK && resp[3]==0);
    const uint8_t ss[]={0x2E,0x53,1}; assert(req(19,ss,3)==3 && resp[2]==BLE_OK && start_off);
    assert(req(19,gs,2)==4 && resp[3]==1);
    const uint8_t ss2[]={0x2E,0x54,2}; assert(req(19,ss2,3)==3 && resp[2]==BLE_INVALID && start_off);
    const uint8_t ssl[]={0x2E,0x55}; assert(req(19,ssl,2)==3 && resp[2]==BLE_BAD_LENGTH);
    start_off=false;
    /* channel names: 0..10 bytes, no control characters */
    const uint8_t cgn[]={0x31,0x56,0x01}; assert(req(19,cgn,3)==4 && resp[0]==0xB1 && resp[2]==BLE_OK && resp[3]==1);
    const uint8_t csn[]={0x32,0x57,0x01,'K','a','b','i','n','e',' ','a','c','h'}; assert(req(19,csn,13)==3 && resp[2]==BLE_OK && !strcmp(ch_names[1],"Kabine ach"));
    assert(req(19,cgn,3)==14 && resp[3]==1 && !memcmp(resp+4,"Kabine ach",10));
    const uint8_t csn_long[]={0x32,0x58,0x01,'1','2','3','4','5','6','7','8','9','0','1'}; assert(req(19,csn_long,14)==3 && resp[2]==BLE_BAD_LENGTH);
    const uint8_t csn_ctl[]={0x32,0x59,0x01,'a',0x0A}; assert(req(19,csn_ctl,5)==3 && resp[2]==BLE_INVALID);
    const uint8_t csn_ch[]={0x32,0x5A,0x04,'a'}; assert(req(19,csn_ch,4)==3 && resp[2]==BLE_INVALID);
    const uint8_t csn_utf[]={0x32,0x5B,0x00,0xC3,0xBC,'b'}; assert(req(19,csn_utf,6)==3 && resp[2]==BLE_OK && !strcmp(ch_names[0],"\xC3\xBC" "b"));
    const uint8_t csn_del[]={0x32,0x5C,0x01}; assert(req(19,csn_del,3)==3 && resp[2]==BLE_OK && !ch_names[1][0]);
    assert(req(14,cgn,3)==4);                                                                           /* empty name fits */
    memset(ch_names,0,sizeof ch_names);
    /* PWM frequency */
    const uint8_t gp[]={0x29,0x46}; assert(req(19,gp,2)==5 && resp[0]==0xA9 && resp[2]==BLE_OK && get16(resp+3)==1000);
    const uint8_t sp[]={0x2A,0x47,0xC8,0x00}; assert(req(19,sp,4)==3 && resp[2]==BLE_OK && pwm_hz==200);
    const uint8_t sp_lo[]={0x2A,0x48,0xC7,0x00}; assert(req(19,sp_lo,4)==3 && resp[2]==BLE_INVALID && pwm_hz==200);  /* 199 Hz */
    const uint8_t sp_hi[]={0x2A,0x49,0xD1,0x07}; assert(req(19,sp_hi,4)==3 && resp[2]==BLE_INVALID);                 /* 2001 Hz */
    const uint8_t sp_len[]={0x2A,0x4A,0xC8}; assert(req(19,sp_len,3)==3 && resp[2]==BLE_BAD_LENGTH);
    assert(req(19,gp,2)==5 && get16(resp+3)==200);
    pwm_hz=1000; linear_mask=0;
    /* channel record shows ENABLED off */
    const uint8_t ch3[]={0x03,0x42,0x02}; assert(req(19,ch3,3)==16 && !(resp[4]&BLE_CH_ENABLED) && !(resp[4]&2u));
    /* invalid: trip not a multiple of 100, out of range, unknown flag, low-light out of range, bad length */
    const uint8_t b1[]={0x21,0x43,0x00,0x01,0xF4,0x01,0xC5,0x09}; assert(req(19,b1,8)==3 && resp[2]==BLE_INVALID);
    const uint8_t b2[]={0x21,0x43,0x00,0x01,0xF4,0x01,0xF3,0x01}; assert(req(19,b2,8)==3 && resp[2]==BLE_INVALID); /* 499 mA */
    const uint8_t b3[]={0x21,0x43,0x00,0x01,0xF4,0x01,0x30,0x25}; assert(req(19,b3,8)==3 && resp[2]==BLE_INVALID); /* 9520 */
    const uint8_t b4[]={0x21,0x43,0x00,0x11,0xF4,0x01,0x88,0x13}; assert(req(19,b4,8)==3 && resp[2]==BLE_INVALID);
    const uint8_t b5[]={0x21,0x43,0x00,0x01,0x63,0x00,0x88,0x13}; assert(req(19,b5,8)==3 && resp[2]==BLE_INVALID);
    const uint8_t b6[]={0x21,0x43,0x04,0x01,0xF4,0x01,0x88,0x13}; assert(req(19,b6,8)==3 && resp[2]==BLE_INVALID);
    assert(req(19,b6,7)==3 && resp[2]==BLE_BAD_LENGTH);
    const uint8_t over6[]={0x21,0x44,0x00,0x01,0xF4,0x01,0x70,0x17}; assert(req(19,over6,8)==3 && resp[2]==BLE_INVALID); /* 6000 */
    /* name: needs more than 19 bytes for 19 characters */
    const uint8_t gn[]={0x22,0x45};
    assert(req(19,gn,2)==3 && resp[2]==BLE_TOO_LONG);
    assert(req(64,gn,2)==22 && resp[2]==BLE_OK && !memcmp(resp+3,"LED-Dimmer-3FA9C21B",19));
    const uint8_t sn[]={0x23,0x46,'S','a','l','o','n'}; assert(req(19,sn,7)==3 && resp[2]==BLE_OK && !strcmp(name,"Salon"));
    const uint8_t sn_bad[]={0x23,0x47,' ','a'}; assert(req(19,sn_bad,4)==3 && resp[2]==BLE_INVALID);
    const uint8_t sn_empty[]={0x23,0x47}; assert(req(19,sn_empty,2)==3 && resp[2]==BLE_BAD_LENGTH);
    uint8_t sn_long[2+25]={0x23,0x48}; memset(sn_long+2,'x',25); assert(req(19,sn_long,27)==3 && resp[2]==BLE_BAD_LENGTH);
    assert(req(19,sn_long,26)==3 && resp[2]==BLE_OK && strlen(name)==24);
    /* NMEA 2000 */
    const uint8_t gq[]={0x24,0x49};
    assert(req(19,gq,2)==3 && resp[2]==BLE_TOO_LONG);
    assert(req(64,gq,2)==22 && resp[3]==40 && resp[4]==40 && resp[7]==2 && resp[8]==0xEF && resp[15]==0x81 && get16(resp+16)==2042 && get32(resp+18)==0x12345u);
    const uint8_t sq[]={0x25,0x4A,50,3,1}; assert(req(19,sq,5)==3 && resp[2]==BLE_OK && set_n2k_args[0]==50 && set_n2k_args[1]==3 && set_n2k_args[2]==1);
    const uint8_t sq1[]={0x25,0x4B,252,0,0}; assert(req(19,sq1,5)==3 && resp[2]==BLE_INVALID);
    const uint8_t sq2[]={0x25,0x4B,50,0,16}; assert(req(19,sq2,5)==3 && resp[2]==BLE_INVALID);
    /* disabled channel: ON answers DISABLED (released but disabled), OFF is fine */
    released_mask|=1u<<2;
    const uint8_t on3[]={0x10,0x4C,0x02,0x01,0x88,0x13}; assert(req(19,on3,6)==16 && resp[2]==BLE_DISABLED);
    const uint8_t off3[]={0x10,0x4D,0x02,0x00,0x00,0x00}; assert(req(19,off3,6)==16 && resp[2]==BLE_OK);
    released_mask&=~(1u<<2); enabled_mask=15u;
    assert(req(19,on3,6)==16 && resp[2]==BLE_NOT_READY); /* locked, not disabled */
}
static void test_update(void) {
    setup();
    const uint8_t info[]={0x30,0x50,0xFA,0x9F,0x02,0x01,0x07,0xFF,0xFF,0xFF};
    assert(req(19,info,10)==3 && resp[0]==0xB0 && resp[2]==BLE_TOO_LONG);       /* 26-byte reply needs a larger MTU */
    assert(req(64,info,10)==29 && resp[2]==BLE_OK && resp[3]==0xFA && resp[6]==0x81 && resp[7]==0x07);
    const uint8_t enter[]={0x30,0x51,0xFA,0x9F,0x02,0x02,0x00,'U','P','D'};
    assert(req(19,enter,10)==11 && resp[2]==BLE_OK && resp[6]==0x82);
    const uint8_t wrong[]={0x30,0x52,0xFB,0x9F,0x02,0x01,0x07,0xFF,0xFF,0xFF};
    assert(req(64,wrong,10)==3 && resp[2]==BLE_INVALID);
    const uint8_t shrt[]={0x30,0x53,0xFA,0x9F,0x02};
    size_t calls=update_calls; assert(req(64,shrt,5)==3 && resp[2]==BLE_BAD_LENGTH && update_calls==calls);
}
static void test_security(void) {
    setup();
    const uint8_t pin[]={0x26,0x60,'6','5','4','3','2','1'}; assert(req(19,pin,8)==3 && resp[0]==0xA6 && resp[2]==BLE_OK && !strcmp(pin_set,"654321"));
    const uint8_t pin_bad[]={0x26,0x61,'6','5','4','3','2','x'}; pin_set[0]=0; assert(req(19,pin_bad,8)==3 && resp[2]==BLE_INVALID && !pin_set[0]);
    const uint8_t pin_short[]={0x26,0x62,'1','2','3'}; assert(req(19,pin_short,5)==3 && resp[2]==BLE_BAD_LENGTH);
    const uint8_t rst[]={0x27,0x63,2,'R','S','T'}; assert(req(19,rst,6)==3 && resp[2]==BLE_OK && reset_level==2);
    const uint8_t rst0[]={0x27,0x64,0,'R','S','T'}; reset_level=0; assert(req(19,rst0,6)==3 && resp[2]==BLE_INVALID && !reset_level);
    const uint8_t rst4[]={0x27,0x65,4,'R','S','T'}; assert(req(19,rst4,6)==3 && resp[2]==BLE_INVALID && !reset_level);
    const uint8_t rstk[]={0x27,0x66,3,'R','S','X'}; assert(req(19,rstk,6)==3 && resp[2]==BLE_INVALID && !reset_level);
    const uint8_t sec[]={0x28,0x67}; assert(req(19,sec,2)==6 && resp[2]==BLE_OK && resp[3]==5 && resp[4]==2 && resp[5]==BLE_SEC_DEFAULT_PIN);
    const uint8_t sec_arg[]={0x28,0x68,0}; assert(req(19,sec_arg,3)==3 && resp[2]==BLE_BAD_LENGTH);
}
static void test_output_config(void) {
    output_config c, back; output_config_default(&c);
    assert(c.enabled==15u && c.trip_ma[0]==5000u && c.trip_ma[3]==5000u && c.pwm_hz==1000u && !c.start_off && !c.names[0][0]);
    assert(output_config_hw_trip(&c)==6000u);
    c.trip_ma[1]=2500; c.enabled=0x0D; c.linear=0x05; c.on_off=0x02; c.start_off=true; c.pwm_hz=250;
    memcpy(c.names[0],"Salon",6); memcpy(c.names[3],"Kabine ach",11);
    settings_value v; assert(output_config_encode(&c,&v) && v.key==SETTINGS_KEY_OUTPUT && v.schema==OUTPUT_CONFIG_SCHEMA && v.length==50);
    assert(v.data[8]==0x5D && v.data[9]==0x82 && !memcmp(v.data+10,"Salon\0\0\0\0\0",10) && !memcmp(v.data+40,"Kabine ach",10));
    assert(output_config_decode(&v,&back) && back.trip_ma[1]==2500 && back.trip_ma[0]==5000 && back.enabled==0x0D && back.linear==0x05);
    assert(back.on_off==0x02 && back.start_off && back.pwm_hz==1000u && !strcmp(back.names[0],"Salon") && !strcmp(back.names[3],"Kabine ach") && !back.names[1][0]);
    /* PWM is not stored, the hardware trip follows the channels */
    c.trip_ma[2]=7300; assert(output_config_hw_trip(&c)==8300u); c.trip_ma[2]=9500; assert(output_config_hw_trip(&c)==9500u);
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) c.trip_ma[i]=500;
    assert(output_config_hw_trip(&c)==2500u);
    /* older schemas: PWM and hardware fields are ignored, names empty, start LAST */
    settings_value old3={0}; old3.key=SETTINGS_KEY_OUTPUT; old3.schema=3; old3.length=15;
    for(unsigned i=0;i<4;i++){old3.data[2*i]=0x88;old3.data[2*i+1]=0x13;}
    old3.data[8]=0x0D; old3.data[9]=0x05; old3.data[10]=0xFA; old3.data[11]=0; old3.data[12]=0x02; old3.data[13]=0x1C; old3.data[14]=0x25;
    assert(output_config_decode(&old3,&back) && back.enabled==0x0D && back.linear==0x05 && back.on_off==0x02 && back.pwm_hz==1000u && !back.start_off && !back.names[0][0]);
    settings_value old2=old3; old2.schema=2; old2.length=12;
    assert(output_config_decode(&old2,&back) && back.linear==0x05 && back.on_off==0u);
    settings_value old=old3; old.schema=1; old.length=9;
    assert(output_config_decode(&old,&back) && back.enabled==0x0D && back.linear==0u);
    old.length=12; assert(!output_config_decode(&old,&back));
    /* schema 4 checks */
    c.trip_ma[0]=5000; assert(output_config_encode(&c,&v));
    settings_value bad=v; bad.data[9]=0x10; assert(!output_config_decode(&bad,&back));          /* on/off bit 4 */
    bad=v; bad.data[9]=0x40; assert(!output_config_decode(&bad,&back));                         /* reserved bit 6 */
    bad=v; bad.data[2]=0xF5; bad.data[3]=0x01; assert(!output_config_decode(&bad,&back));       /* 501 mA */
    bad=v; bad.length=49; assert(!output_config_decode(&bad,&back));
    bad=v; bad.schema=5; assert(!output_config_decode(&bad,&back));
    bad=v; bad.data[16]='x'; assert(!output_config_decode(&bad,&back));                         /* text after the end of "Salon" */
    bad=v; bad.data[20]=0x07; assert(!output_config_decode(&bad,&back));                        /* control character */
    bad=v; memset(bad.data+20,'A',10); assert(output_config_decode(&bad,&back) && !strcmp(back.names[1],"AAAAAAAAAA"));
    c.names[2][0]=0x1F; c.names[2][1]=0; assert(!output_config_encode(&c,&v)); c.names[2][0]=0;
    c.trip_ma[2]=400; assert(!output_config_encode(&c,&v)); c.trip_ma[2]=9500; assert(!output_config_encode(&c,&v));
    v.data[4]=0x1C; v.data[5]=0x25;
    assert(output_config_decode(&v,&back) && back.trip_ma[2]==5000 && !strcmp(back.names[0],"Salon"));
    v.data[4]++; assert(!output_config_decode(&v,&back));
    assert(output_config_trip_valid(500) && output_config_trip_valid(5000) && !output_config_trip_valid(5100) && !output_config_trip_valid(9500) && !output_config_trip_valid(9600) && !output_config_trip_valid(550));
    assert(output_config_name_valid("",0) && output_config_name_valid("1234567890",10) && !output_config_name_valid("12345678901",11) && !output_config_name_valid("a\x7F",2));
}
static void test_curve(void) {
    /* CIE 1931: 0 -> 0, 1 % -> 0.11 %, 5 % -> 0.55 %, 50 % -> 18.4 %, 100 % -> 100 %; never 0 above 0 */
    assert(pwm_curve_duty(0,false)==0 && pwm_curve_duty(0,true)==0);
    assert(pwm_curve_duty(100,false)==73 && pwm_curve_duty(500,false)==363 && pwm_curve_duty(5000,false)==12071);
    assert(pwm_curve_duty(10000,false)==PWM_DUTY_FULL && pwm_curve_duty(12000,false)==PWM_DUTY_FULL);
    assert(pwm_curve_duty(1,false)>=1 && pwm_curve_duty(1,true)>=1);
    assert(pwm_curve_duty(5000,true)==32768 && pwm_curve_duty(10000,true)==PWM_DUTY_FULL);
    uint16_t last=0;
    for(uint32_t l=1;l<=10000u;l++) { uint16_t dty=pwm_curve_duty((uint16_t)l,false); assert(dty>=last); last=dty; } /* monotonic */
    assert(pwm_curve_duty(150,false)==(73+145+1)/2);                                                                 /* interpolation */
    /* timing for TIM8 (144 MHz, 16 bit): highest resolution */
    uint16_t psc, arr;
    assert(pwm_timing(144000000u,1000,&psc,&arr) && psc==2 && arr==47999);
    assert(pwm_timing(144000000u,2000,&psc,&arr) && psc==1 && arr==35999);
    assert(pwm_timing(144000000u,200,&psc,&arr) && psc==10 && arr==65454u);
    for(uint32_t hz=PWM_HZ_MIN;hz<=PWM_HZ_MAX;hz++) {
        assert(pwm_timing(144000000u,hz,&psc,&arr));
        double f=144e6/((psc+1.0)*(arr+1.0)); assert(f>hz*0.999 && f<hz*1.001 && arr>=30000u && arr<=65534u);
    }
    assert(!pwm_timing(144000000u,199,&psc,&arr) && !pwm_timing(144000000u,2001,&psc,&arr));
    /* compare values */
    assert(pwm_ccr(0,48000)==0 && pwm_ccr(PWM_DUTY_FULL,48000)==48000 && pwm_ccr(1,48000)==1 && pwm_ccr(73,48000)==53);
}
static void test_trace(void) {
    setup();
    uint8_t q[]={BLE_OP_TRACE,1,0,6,0,0};
    assert(req(19,q,4)==3 && resp[2]==BLE_INVALID);
    q[3]=0;
    assert(req(19,q,4)==4);
    q[3]=resp[3]; q[2]=2;
    assert(req(19,q,6)==3 && resp[2]==BLE_BUSY);
    uint16_t raw[]={4095,0,0,0,0,4095};
    trace_sample(raw,10);
    raw[0]=0;
    trace_sample(raw,25);
    trace_finish(10);
    assert(req(8,q,6)==3 && resp[2]==BLE_TOO_LONG);
    assert(req(9,q,6)==9 && resp[3]==2 && resp[5]==10 && resp[7]+256*resp[8]==36300);
    q[4]=1;
    assert(req(19,q,6)==9 && resp[5]==25 && !resp[7]);
    q[2]=1; q[3]=5;
    assert(req(19,q,4)==4);
    q[2]=3; q[3]=resp[3];
    trace_sample(raw,0);
    raw[5]=0;
    trace_sample(raw,0);
    trace_finish(200);
    assert(req(19,q,4)==11 && resp[3]==200 && !resp[7] && resp[9]+256*resp[10]==16500);
    assert(req(19,q,4)==3 && resp[2]==BLE_BUSY);
    q[2]=4;
    assert(req(19,q,4)==3 && resp[2]==BLE_OK);
}

int main(void) {
    test_trace();
    test_curve();
    test_codec();
    test_device_id();
    test_requests();
    test_control();
    test_events();
    test_config();
    test_output_config();
    test_update();
    test_security();
    puts("test_ble_proto: all tests passed");
    return 0;
}
