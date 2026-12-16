/**
 * @file current_average.c
 * @brief Block mean of current samples (see current_average.h).
 */
#include "current_average.h"
#include <stddef.h>
/* Public API: see current_average.h. */
bool current_average_begin(current_average *a, uint32_t expected) {
    if (!a) return false;
    *a=(current_average){0};
    if (!expected) { a->quality=CURRENT_UNAVAILABLE; return false; }
    a->expected_samples=expected; a->active=true; a->quality=CURRENT_VALID;
    return true;
}
void current_average_push(current_average *a, uint32_t measured, current_quality q) {
    if(!a || !a->active) return;
    if(q==CURRENT_FAULT) a->quality=CURRENT_FAULT;
    else if(q!=CURRENT_VALID && a->quality!=CURRENT_FAULT) a->quality=CURRENT_UNAVAILABLE;
    if(a->samples>=a->expected_samples) {
        if(a->quality!=CURRENT_FAULT) a->quality=CURRENT_UNAVAILABLE;
        return;
    }
    a->samples++;
    /* Invalid samples invalidate the entire block; never quietly bias its mean. */
    if(q==CURRENT_VALID) a->sum_ua+=measured;
}
current_reading current_average_finish(current_average *a,uint32_t now) {
    current_reading r={0,0,now,CURRENT_UNAVAILABLE};
    if(!a || !a->active) return r;
    a->active=false;r.samples=a->samples;r.quality=a->quality;
    if(a->samples!=a->expected_samples && r.quality!=CURRENT_FAULT) r.quality=CURRENT_UNAVAILABLE;
    if(r.quality==CURRENT_VALID) {
        /* Quotient/remainder rounding avoids overflow of sum + samples/2. */
        uint64_t mean=a->sum_ua/a->samples;
        if((a->sum_ua%a->samples)*2u>=a->samples) mean++;
        r.mean_ua=(uint32_t)mean;
    }
    return r;
}

/* Trapezoidal integration between samples, nearest sample to each boundary.
 * Only measured ADC values and timer timestamps enter the integral. */
void current_period_sample(current_period *p,uint32_t tick,uint16_t raw,uint32_t max_gap) {
    uint32_t dt=tick-p->last_tick;
    if(dt>max_gap || (p->count && tick<=p->last_tick)) p->gap=true;
    p->area2+=(uint64_t)dt*(raw+(p->count ? p->last : raw));
    p->last=raw; p->last_tick=tick; p->count++;
}
bool current_period_mean(const current_period *p,uint32_t period,uint32_t max_gap,uint16_t *raw) {
    if(p->gap || p->count<8u || p->last_tick>=period || period-p->last_tick>max_gap) return false;
    uint64_t total=p->area2+2ull*p->last*(period-p->last_tick);
    *raw=(uint16_t)((total+period)/(2ull*period));
    return true;
}
