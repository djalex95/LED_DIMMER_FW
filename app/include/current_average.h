#ifndef CURRENT_AVERAGE_H
#define CURRENT_AVERAGE_H
#include <stdbool.h>
#include <stdint.h>
/* One instance per channel. Only uniformly spaced, calibrated samples from
   one settled DSEL channel may enter a block. Caller chooses whole PWM periods;
   neither duty nor nominal full-load current is an input to this module. */
typedef enum { CURRENT_VALID, CURRENT_UNAVAILABLE, CURRENT_FAULT } current_quality;
typedef struct {
    uint64_t sum_ua;
    uint32_t samples, expected_samples;
    bool active;
    current_quality quality;
} current_average;
typedef struct {
    uint32_t mean_ua, samples, timestamp_ms;
    current_quality quality;
} current_reading;
bool current_average_begin(current_average *, uint32_t expected_samples);
void current_average_push(current_average *, uint32_t measured_ua, current_quality);
current_reading current_average_finish(current_average *, uint32_t timestamp_ms);
#endif
