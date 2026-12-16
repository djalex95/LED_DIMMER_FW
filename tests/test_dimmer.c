/**
 * @file test_dimmer.c
 * @brief Host test of the channel state machine and button gestures (dimmer.c):
 *        click, double click, long press, dimming, low light, faults, restore.
 */
#include "dimmer.h"
#include "dimmer_runtime.h"
#include "pwm_curve.h"
#include <assert.h>
#include <stdio.h>
/** @brief Recorded output state of the fake hardware. */
typedef struct { bool on[4]; uint16_t duty[4]; dimmer_result result; unsigned calls; } hardware;
/** @brief Fake output driver: records the requested state, returns hardware::result. */
static dimmer_result apply(void *ctx,unsigned i,bool on,uint16_t duty) {
    hardware *h=ctx; ++h->calls;
    if(h->result!=DIMMER_OK) return h->result;
    h->on[i]=on;h->duty[i]=duty;return DIMMER_OK;
}
/** @brief Fresh dimmer on cleared fake hardware. */
static void init(dimmer *d,hardware *h) { *h=(hardware){0};dimmer_init(d,apply,h); }
/** @brief Feeds a button input change (bit mask of pressed buttons) at time @p at. */
static void edge(dimmer *d,uint8_t mask,uint32_t at) {
    dimmer_buttons_poll(d,mask,at);dimmer_buttons_poll(d,mask,at+DIMMER_DEBOUNCE_MS);
}
/** @brief Short press of button @p i (80 ms). */
static void click(dimmer *d,unsigned i,uint32_t at) { edge(d, (uint8_t)(1u<<i),at);edge(d,0,at+80); }
/** @brief Runs all checks; aborts via assert() on the first failure. */
int main(void) {
    dimmer d;hardware h;init(&d,&h);
    assert(!d.channels[0].on && h.calls==4);
    assert(dimmer_set(&d,4,true,500,0)==DIMMER_INVALID);
    assert(dimmer_set(&d,0,true,1,0)==DIMMER_INVALID);
    assert(dimmer_set(&d,0,false,1,0)==DIMMER_INVALID);
    assert(dimmer_set(&d,0,true,3500,100)==DIMMER_OK);
    assert(dimmer_set(&d,0,false,0,200)==DIMMER_OK);
    assert(d.channels[0].brightness==3500 && !h.on[0]);
    click(&d,0,300);assert(!d.channels[0].on);
    dimmer_buttons_poll(&d,0,760);assert(d.channels[0].on && h.duty[0]==3500);
    init(&d,&h);click(&d,0,100);click(&d,0,300);
    assert(d.channels[0].on && d.channels[0].brightness==DIMMER_FULL_SCALE);
    dimmer_buttons_poll(&d,0,900);assert(d.channels[0].on); /* no extra single click */
    init(&d,&h);edge(&d,1,100);dimmer_buttons_poll(&d,1,730);
    assert(d.channels[0].on && d.channels[0].brightness==DIMMER_LOW_LIGHT);
    dimmer_buttons_poll(&d,1,5000);assert(d.channels[0].brightness==DIMMER_LOW_LIGHT);
    edge(&d,0,5100);dimmer_buttons_poll(&d,0,6000);assert(d.channels[0].on);
    edge(&d,1,6100);dimmer_buttons_poll(&d,1,6730);dimmer_buttons_poll(&d,1,8730);
    assert(d.channels[0].brightness==DIMMER_LOW_LIGHT+(DIMMER_FULL_SCALE-DIMMER_MIN_LIGHT)/2);
    edge(&d,0,8800);edge(&d,1,9000);dimmer_buttons_poll(&d,1,9630);dimmer_buttons_poll(&d,1,13630);
    assert(d.channels[0].brightness==DIMMER_MIN_LIGHT); /* reversed, clamped */
    assert(dimmer_set(&d,0,true,7000,14000)==DIMMER_OK);
    dimmer_buttons_poll(&d,1,19000);assert(d.channels[0].brightness==7000); /* external SET cancels hold */
    dimmer_trip(&d,0,DIMMER_FAULT_OVERCURRENT,19001);
    assert(!h.on[0] && !d.channels[0].on);
    assert(dimmer_set(&d,0,true,3000,19002)==DIMMER_LOCKED);
    assert(dimmer_reset_fault(&d,0)==DIMMER_OK && !h.on[0]);
    assert(dimmer_reset_fault(&d,0)==DIMMER_OK); /* idempotent */
    assert(dimmer_set(&d,0,true,3000,20000)==DIMMER_OK);
    assert(!dimmer_save_due(&d,29999) && dimmer_save_due(&d,30000));
    dimmer_snapshot snapshot;dimmer_get_snapshot(&d,&snapshot);
    assert(dimmer_set(&d,1,true,5000,30001)==DIMMER_OK);
    dimmer_saved(&d,snapshot.revision);assert(d.revision!=d.saved_revision);
    assert(!dimmer_save_due(&d,40000) && dimmer_save_due(&d,40001));
    dimmer_saved(&d,d.revision);assert(!dimmer_save_due(&d,50000));
    init(&d,&h);h.result=DIMMER_NOT_READY;
    assert(dimmer_set(&d,0,true,5000,0)==DIMMER_NOT_READY && !d.channels[0].on && !d.channels[0].faults);
    h.result=DIMMER_IO_ERROR;assert(dimmer_set(&d,0,true,5000,0)==DIMMER_IO_ERROR);
    assert(d.channels[0].faults & DIMMER_FAULT_OUTPUT);
    init(&d,&h);edge(&d,3,100);edge(&d,0,180);dimmer_buttons_poll(&d,0,560);
    assert(d.channels[0].on && d.channels[1].on && !d.channels[2].on);
    init(&d,&h);dimmer_buttons_poll(&d,1,0);dimmer_buttons_poll(&d,0,10);dimmer_buttons_poll(&d,0,1000);
    assert(!d.channels[0].on); /* bounce */
    init(&d,&h);uint32_t t=UINT32_MAX-200u;click(&d,0,t);dimmer_buttons_poll(&d,0,t+500u);
    assert(d.channels[0].on); /* timer rollover */
    init(&d,&h);click(&d,0,100);edge(&d,1,550);assert(!d.channels[0].on); /* last valid double starts inside 350 ms */
    edge(&d,0,630);assert(d.channels[0].on);
    init(&d,&h);click(&d,0,100);edge(&d,1,600);assert(d.channels[0].on); /* late second press is new gesture */
    edge(&d,0,680);dimmer_buttons_poll(&d,0,1060);assert(!d.channels[0].on);
    /* M1: a trip while the button is idle must not swallow the first click after reset. */
    init(&d,&h);dimmer_trip(&d,0,DIMMER_FAULT_OVERCURRENT,100);dimmer_buttons_poll(&d,0,200);
    assert(dimmer_reset_fault(&d,0)==DIMMER_OK);click(&d,0,60000);dimmer_buttons_poll(&d,0,60500);
    assert(d.channels[0].on);
    /* A bounce shorter than debounce during an external SET must not suppress the next gesture. */
    init(&d,&h);dimmer_buttons_poll(&d,1,100);assert(dimmer_set(&d,0,false,4000,105)==DIMMER_OK);
    dimmer_buttons_poll(&d,0,110);dimmer_buttons_poll(&d,0,200);click(&d,0,1000);dimmer_buttons_poll(&d,0,1500);
    assert(d.channels[0].on && h.duty[0]==4000);
    /* M2: OFF that fails without IO_ERROR still latches an output fault. */
    init(&d,&h);assert(dimmer_set(&d,1,true,5000,0)==DIMMER_OK);h.result=DIMMER_NOT_READY;
    assert(dimmer_set(&d,1,false,0,10)==DIMMER_NOT_READY);
    assert(!d.channels[1].on && (d.channels[1].faults & DIMMER_FAULT_OUTPUT));
    h.result=DIMMER_OK;assert(dimmer_set(&d,1,true,5000,20)==DIMMER_LOCKED);
    /* Ramp starts from the applied level. */
    init(&d,&h);assert(dimmer_set(&d,0,true,5000,0)==DIMMER_OK && d.channels[0].level==5000);
    /* M5: a pending restore is retried until the output accepts it. */
    init(&d,&h);dimmer_snapshot rs={0};
    for(unsigned k=0;k<DIMMER_CHANNELS;k++){rs.channels[k].brightness=4200;rs.channels[k].low_light=500;}
    rs.channels[0].on=rs.channels[1].on=rs.channels[2].on=true;assert(dimmer_restore(&d,&rs));
    h.result=DIMMER_NOT_READY;dimmer_restore_try(&d,0);dimmer_restore_try(&d,100);
    assert(!d.channels[0].on && d.channels[0].restore_pending);
    /* A user command cancels the automatic restore even if it fails. */
    assert(dimmer_set(&d,1,true,6000,150)==DIMMER_NOT_READY && !d.channels[1].restore_pending);
    click(&d,2,200);dimmer_buttons_poll(&d,0,700);assert(!d.channels[2].restore_pending);
    h.result=DIMMER_OK;dimmer_restore_try(&d,800);
    assert(d.channels[0].on && h.duty[0]==4200 && !d.channels[1].on && !d.channels[2].on);
    dimmer_get_snapshot(&d,&snapshot);assert(snapshot.channels[0].on && !snapshot.channels[1].on && !snapshot.channels[2].on);
    /* A rejected ON (outputs locked) cancels the restore once: exactly one save, then nothing is due. */
    init(&d,&h);assert(dimmer_restore(&d,&rs));h.result=DIMMER_NOT_READY;
    assert(dimmer_set(&d,0,true,5000,1000)==DIMMER_NOT_READY && !d.channels[0].restore_pending);
    assert(d.revision!=d.saved_revision && dimmer_save_due(&d,1000+DIMMER_SAVE_DELAY_MS));
    dimmer_get_snapshot(&d,&snapshot);dimmer_saved(&d,snapshot.revision);
    assert(!dimmer_save_due(&d,1000+2*DIMMER_SAVE_DELAY_MS));
    for(uint32_t k=0;k<10;k++){ /* repeated rejected ONs and restore retries change nothing */
        assert(dimmer_set(&d,0,true,5000,20000+k*100)==DIMMER_NOT_READY);dimmer_restore_try(&d,20000+k*100);
    }
    assert(d.revision==snapshot.revision && !dimmer_save_due(&d,100000));
    /* On/off channel: ON is always 100 % (LAST kept), every press toggles at once, hold does the same. */
    init(&d,&h);assert(dimmer_set(&d,1,true,3000,100)==DIMMER_OK);
    assert(dimmer_set_on_off(&d,1,true,110)==DIMMER_OK && h.duty[1]==DIMMER_FULL_SCALE && d.channels[1].level==DIMMER_FULL_SCALE);
    assert(d.channels[1].brightness==3000 && dimmer_set_on_off(&d,4,true,110)==DIMMER_INVALID);
    assert(dimmer_set(&d,1,true,2000,120)==DIMMER_OK && h.duty[1]==DIMMER_FULL_SCALE && d.channels[1].brightness==3000);
    edge(&d,2,200);assert(!d.channels[1].on && !h.on[1]);          /* press: off at once, no double-click wait */
    edge(&d,0,280);dimmer_buttons_poll(&d,0,800);assert(!d.channels[1].on);
    edge(&d,2,900);assert(d.channels[1].on && h.duty[1]==DIMMER_FULL_SCALE);
    dimmer_buttons_poll(&d,2,1600);dimmer_buttons_poll(&d,2,2500);   /* hold: no ramp, no low light */
    assert(d.channels[1].on && h.duty[1]==DIMMER_FULL_SCALE);
    edge(&d,0,2600);edge(&d,2,2700);edge(&d,0,2780);edge(&d,2,2850); /* fast double press: off, on */
    assert(d.channels[1].on && h.duty[1]==DIMMER_FULL_SCALE);
    edge(&d,0,2950);dimmer_buttons_poll(&d,0,3500);assert(d.channels[1].on);
    /* back to dimming: the ON channel returns to LAST */
    assert(dimmer_set_on_off(&d,1,false,3600)==DIMMER_OK && h.duty[1]==3000 && d.channels[1].level==3000);
    assert(dimmer_set_on_off(&d,1,false,3700)==DIMMER_OK);
    /* restore of an on/off channel starts at 100 % */
    dimmer_snapshot snap2;dimmer_get_snapshot(&d,&snap2);init(&d,&h);
    assert(dimmer_set_on_off(&d,1,true,0)==DIMMER_OK && dimmer_restore(&d,&snap2));
    dimmer_restore_try(&d,10);assert(d.channels[1].on && h.duty[1]==DIMMER_FULL_SCALE && d.channels[1].brightness==3000);
    /* Tripped channel, button: first click only clears the fault (stays off), second click switches on. */
    init(&d,&h);assert(dimmer_set(&d,1,true,4000,100)==DIMMER_OK);dimmer_trip(&d,1,DIMMER_FAULT_OVERCURRENT,200);
    assert(!d.channels[1].on && d.channels[1].faults);dimmer_buttons_poll(&d,0,250); /* buttons are polled every 10 ms */
    click(&d,1,300);dimmer_buttons_poll(&d,0,900);assert(!d.channels[1].on && !d.channels[1].faults && !h.on[1]);
    click(&d,1,1000);dimmer_buttons_poll(&d,0,1600);assert(d.channels[1].on && h.duty[1]==4000);
    /* Same over dimmer_set: LOCKED first, then OK. */
    dimmer_trip(&d,1,DIMMER_FAULT_OVERCURRENT,1700);
    assert(dimmer_set(&d,1,true,0x0FA0,1800)==DIMMER_LOCKED && !d.channels[1].faults && !d.channels[1].on);
    assert(dimmer_set(&d,1,true,0x0FA0,1900)==DIMMER_OK && d.channels[1].on);
    /* A failing OFF keeps the fault: no unlock. */
    dimmer_trip(&d,1,DIMMER_FAULT_OVERCURRENT,2000);h.result=DIMMER_IO_ERROR;
    assert(dimmer_set(&d,1,true,4000,2100)==DIMMER_IO_ERROR && d.channels[1].faults);h.result=DIMMER_OK;
    init(&d,&h); assert(dimmer_restore(&d,&rs));
    assert(d.channels[0].restore_pending && dimmer_set(&d,0,false,0,10)==DIMMER_OK);
    dimmer_restore_try(&d,110); dimmer_get_snapshot(&d,&snapshot);
    assert(!snapshot.channels[0].on && !h.on[0] && d.revision);
    dimmer_command cmd={0}; cmd.kind=DIMMER_CMD_SET; cmd.on=true;
    uint32_t before=d.fault_epoch[0];
    dimmer_trip(&d,0,DIMMER_FAULT_DRIVER,120);
    assert(dimmer_command_stale(&d,&cmd,before));
    cmd.kind=DIMMER_CMD_RESET_FAULT; assert(dimmer_command_stale(&d,&cmd,before));
    cmd.kind=DIMMER_CMD_SET; cmd.on=false; assert(!dimmer_command_stale(&d,&cmd,before));
    cmd.on=true; uint32_t trip=d.fault_epoch[0]; assert(!dimmer_command_stale(&d,&cmd,trip));
    assert(dimmer_set(&d,0,true,500,130)==DIMMER_LOCKED && dimmer_command_stale(&d,&cmd,trip));
    /* Low-light and LAST use brightness units. Only the driver applies the curve. */
    init(&d,&h); edge(&d,1,100); dimmer_buttons_poll(&d,1,800);
    dimmer_get_snapshot(&d,&snapshot);
    assert(h.duty[0]==500 && snapshot.channels[0].brightness==500);
    assert(pwm_curve_duty(h.duty[0],false)==363 && pwm_curve_duty(h.duty[0],true)==3277);
    init(&d,&h); assert(dimmer_configure(&d,0,1200,0)==DIMMER_OK);
    edge(&d,1,100); dimmer_buttons_poll(&d,1,800);
    assert(h.duty[0]==1200 && d.channels[0].brightness==1200);
    puts("PASS: buttons, ramps, arbitration, fault latch, persistence deadline, wraparound, output failures and on/off channels");return 0;
}
