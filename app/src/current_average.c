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
