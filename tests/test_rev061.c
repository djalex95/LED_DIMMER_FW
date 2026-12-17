/* Production controller + Rev 0.6.1 driver, simulated timer and analog I/O. */
#include "output_rev061.h"
#include "adc_trace.h"
#include "rev061_io.h"
#include "mx_system.h"
#include <assert.h>
#include <stdio.h>

GPIO_TypeDef ports[4];
fake_timer timer;
static dimmer controller;
static uint32_t now, alerts, persistent, last_reset, dac, faults[4];
static uint16_t samples[4];
static bool adc_fail;

uint32_t HAL_GetTick(void) { return now; }
bool rev061_adc_start(void) { return true; }
bool rev061_scan(volatile uint16_t raw[6])
{
    if (adc_fail) return false;
    timer.CNT=(timer.CNT+2000u)%(timer.ARR+1u);
    raw[0]=raw[1]=1354;
    for (unsigned i=0;i<4;i++) raw[i+2]=samples[i];
    return true;
}
uint32_t rev061_alerts(void) { return alerts; }
void dimmer_runtime_trip(unsigned i,uint32_t f) { faults[i]|=f; }
static bool limit(void *ctx,uint16_t ma) { (void)ctx; dac=ma; return true; }
static bool ready(void *ctx) { (void)ctx; return true; }
static bool reset(void *ctx,uint32_t mask,bool low)
{
    (void)ctx;
    for (unsigned i=0;i<4;i++) if (mask & (1u<<i)) {
        assert(!(timer.CCER & (1u<<(4*i))));
        assert(((GPIOB->MODER>>(6+2*i)) & 3u)==1);
    }
    if (low) {
        last_reset=mask;
        alerts &= ~(mask & ~persistent);
    }
    return true;
}
static bool hold(void *ctx,uint32_t us) { (void)ctx; return us>=1; }
static bool high(void *ctx,uint32_t *mask) { (void)ctx; *mask=15u^alerts; return true; }
ina301_io rev061_adapter(bool (*off)(void *,uint32_t))
{
    return (ina301_io){NULL,off,limit,ready,reset,hold,high};
}
static void step(void)
{
    now+=10;
    rev061_service(now);
    for (unsigned i=0;i<4;i++) if (faults[i]) {
        dimmer_trip(&controller,i,faults[i],now);
        faults[i]=0;
    }
}
static dimmer_result on(unsigned i) { return dimmer_set(&controller,i,true,5000,now); }
int main(void)
{
    dimmer *d=&controller;
    output_config cfg;
    output_config_default(&cfg);
    cfg.linear=15;
    dimmer_init(d,output_stage_apply,NULL);
    d->ack_fault=rev061_ack;
    assert(output_stage_start() && rev061_configure(&cfg));
    assert(!timer.CCER && last_reset==15 && dac==6000 && timer.ARR==47999);
    uint8_t start_trace[]={0,0}, data[16];
    size_t bytes=sizeof data;
    assert(trace_request(start_trace,2,data,&bytes)==BLE_OK);
    step();
    uint8_t read_trace[]={2,data[0],0,0};
    bytes=sizeof data;
    assert(trace_request(read_trace,4,data,&bytes)==BLE_OK);
    assert(!timer.CCER && bytes==14 && data[0]==24 && data[2]==41 && data[6]==83);
    for (unsigned i=0;i<4;i++) {
        assert(on(i)==DIMMER_NOT_READY);
        assert(output_stage_release(i) && on(i)==DIMMER_OK);
        samples[i]=248;
    }
    assert(timer.CCER==0x1111 && timer.CCR1==24000 && timer.CCR4==24000);
    output_config other=cfg;
    other.pwm_hz=200;
    assert(!rev061_configure(&other) && timer.ARR==47999);
    step();
    output_current c;
    output_stage_current(2,&c);
    assert(c.valid && c.mean_ma==999 && c.peak_ma==999);
    alerts=5; persistent=1;
    rev061_edge(0); rev061_edge(2);
    assert(((GPIOB->MODER>>6)&255u)==0x99u);
    step();
    assert(timer.CCER==0x1010 && timer.CCR1==0 && timer.CCR3==0);
    assert(d->channels[0].faults && d->channels[2].faults && !d->channels[1].faults);
    assert(dimmer_reset_fault(d,0)==DIMMER_LOCKED && d->channels[0].faults);
    assert(last_reset==1 && alerts==5);
    assert(on(2)==DIMMER_LOCKED && !d->channels[2].on && last_reset==4);
    assert(on(2)==DIMMER_OK && timer.CCER==0x1110);
    persistent=0;
    assert(dimmer_reset_fault(d,0)==DIMMER_OK && timer.CCR1==0);
    assert(on(0)==DIMMER_OK);
    rev061_edge(3); /* Line high again before polling. */
    step();
    assert(d->channels[3].faults && !timer.CCR4);
    samples[1]=1600;
    step(); assert(!d->channels[1].faults);
    step(); assert(d->channels[1].faults==DIMMER_FAULT_OVERCURRENT);
    assert(timer.CCR2==0 && timer.CCR1 && timer.CCR3);
    for (unsigned i=0;i<4;i++) assert(dimmer_set(d,i,false,0,now)==DIMMER_OK);
    for (unsigned i=0;i<4;i++) other.trip_ma[i]=1000;
    assert(rev061_configure(&other) && dac==2500 && timer.PSC==10 && timer.ARR==65454);
    assert(on(0)==DIMMER_OK);
    assert(dimmer_set(d,0,true,100,now)==DIMMER_OK);
    samples[0]=1;
    step();
    output_stage_current(0,&c);
    assert(!c.valid); /* PWM pulse shorter than a scan, even with ADC offset */
    assert(dimmer_set(d,0,true,5000,now)==DIMMER_OK);
    adc_fail=true;
    step();
    assert(!timer.CCER && !output_stage_released() && !output_stage_release(0));
    assert(dimmer_reset_fault(d,0)!=DIMMER_OK && on(0)!=DIMMER_OK);
    puts("PASS Rev 0.6.1");
    return 0;
}
