/**
 * @file test_current_average.c
 * @brief Host test of the current averaging filter (current_average.c).
 */
#include "current_average.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    current_average a,b;
    assert(current_average_begin(&a,100));assert(current_average_begin(&b,100));
    for(unsigned i=0;i<100;i++) {
        current_average_push(&a,i<50 ? 5000000u : 0,CURRENT_VALID);
        current_average_push(&b,1000000u,CURRENT_VALID);
    }
    current_reading r=current_average_finish(&a,200);
    assert(r.quality==CURRENT_VALID && r.mean_ua==2500000 && r.timestamp_ms==200);
    assert(current_average_finish(&b,200).mean_ua==1000000);
    assert(current_average_finish(&a,300).quality==CURRENT_UNAVAILABLE);
    assert(current_average_begin(&a,100));
    for(unsigned i=0;i<100;i++)current_average_push(&a,i<5 ? 5000000u : 0,CURRENT_VALID);
    assert(current_average_finish(&a,400).mean_ua==250000); /* measured 5% waveform, no duty input */
    assert(current_average_begin(&a,3));
    current_average_push(&a,0,CURRENT_VALID);current_average_push(&a,1000000,CURRENT_VALID);current_average_push(&a,5000000,CURRENT_VALID);
    assert(current_average_finish(&a,500).mean_ua==2000000); /* actual nonrectangular samples */
    assert(current_average_begin(&a,2));current_average_push(&a,123,CURRENT_VALID);
    assert(current_average_finish(&a,0).quality==CURRENT_UNAVAILABLE);
    assert(current_average_begin(&a,1));current_average_push(&a,123,CURRENT_VALID);current_average_push(&a,123,CURRENT_VALID);
    assert(current_average_finish(&a,0).quality==CURRENT_UNAVAILABLE);
    assert(current_average_begin(&a,2));current_average_push(&a,0,CURRENT_FAULT);current_average_push(&a,0,CURRENT_UNAVAILABLE);
    r=current_average_finish(&a,0);assert(r.quality==CURRENT_FAULT && !r.mean_ua);
    assert(current_average_begin(&a,2));current_average_push(&a,0,CURRENT_UNAVAILABLE);current_average_push(&a,5000000,CURRENT_VALID);
    assert(current_average_finish(&a,0).quality==CURRENT_UNAVAILABLE);
    assert(!current_average_begin(&a,0));assert(current_average_finish(&a,0).quality==CURRENT_UNAVAILABLE);
    assert(current_average_begin(&a,2));current_average_push(&a,UINT32_MAX,CURRENT_VALID);current_average_push(&a,UINT32_MAX,CURRENT_VALID);
    assert(current_average_finish(&a,0).mean_ua==UINT32_MAX);
    current_period p={0};
    uint16_t raw;
    for(unsigned t=5;t<100;t+=10) current_period_sample(&p,t,t<50 ? 4000 : 0,12);
    assert(current_period_mean(&p,100,12,&raw) && raw==2000);
    assert(!current_period_mean(&p,120,12,&raw)); /* incomplete */
    p=(current_period){0};
    for(unsigned t=5;t<100;t+=10) if(t!=45) current_period_sample(&p,t,123,12);
    assert(!current_period_mean(&p,100,12,&raw));
    puts("PASS: measured means, channel isolation, invalid/fault blocks and integer limits");return 0;
}
