/**
 * @file pwm_curve.c
 * @brief Dimming curve and PWM timing (see pwm_curve.h).
 */
#include "pwm_curve.h"
#include "dimmer_config.h"

/** @brief CIE 1931 lightness: relative luminance (x 65535) for L* = 0..100 %. */
static const uint16_t cie[101]={
        0,   73,  145,  218,  290,  363,  435,  508,  580,  656,
      738,  826,  922, 1024, 1134, 1251, 1376, 1509, 1650, 1800,
     1959, 2127, 2304, 2491, 2687, 2894, 3111, 3338, 3576, 3826,
     4087, 4359, 4643, 4940, 5248, 5569, 5903, 6251, 6611, 6985,
     7373, 7775, 8192, 8623, 9069, 9530,10006,10498,11006,11530,
    12071,12628,13202,13793,14401,15027,15671,16333,17014,17713,
    18431,19168,19924,20700,21497,22313,23149,24007,24885,25784,
    26705,27648,28612,29598,30607,31639,32694,33771,34872,35997,
    37146,38319,39516,40738,41986,43258,44555,45879,47228,48603,
    50005,51434,52890,54372,55883,57421,58987,60581,62203,63855,
    65535
};

/* Public API: see pwm_curve.h. */
uint16_t pwm_curve_duty(uint16_t level, bool linear) {
    uint32_t l=level>DIMMER_FULL_SCALE ? DIMMER_FULL_SCALE : level;
    if(!l) return 0;
    uint32_t d;
    if(linear) d=(l*PWM_DUTY_FULL+DIMMER_FULL_SCALE/2u)/DIMMER_FULL_SCALE;
    else {
        uint32_t i=l/100u, f=l%100u; /* table step = 1 % = 100 units */
        d=i>=100u ? cie[100] : (cie[i]*(100u-f)+cie[i+1u]*f+50u)/100u;
    }
    return (uint16_t)(d ? d : 1u);
}
bool pwm_hz_valid(uint32_t hz) { return hz>=PWM_HZ_MIN && hz<=PWM_HZ_MAX; }
bool pwm_timing(uint32_t clock_hz, uint32_t hz, uint16_t *psc, uint16_t *arr) {
    if(!psc || !arr || !pwm_hz_valid(hz) || !clock_hz) return false;
    uint64_t counts=((uint64_t)clock_hz+hz/2u)/hz;              /* timer clocks per period */
    uint64_t div=(counts+65534u)/65535u; if(!div) div=1u;        /* smallest prescaler with period <= 65535 (CCR = period: off) */
    uint64_t period=((uint64_t)clock_hz+(div*hz)/2u)/(div*hz);
    if(period>65535u) period=65535u;
    if(period<2u || div>65536u) return false;
    *psc=(uint16_t)(div-1u); *arr=(uint16_t)(period-1u);
    return true;
}
uint32_t pwm_ccr(uint16_t duty, uint32_t period) {
    if(!duty) return 0;
    uint32_t c=(uint32_t)(((uint64_t)period*duty+PWM_DUTY_FULL/2u)/PWM_DUTY_FULL);
    return c ? c : 1u;
}
