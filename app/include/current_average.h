/**
 * @file current_average.h
 * @brief Block averaging of calibrated load current samples.
 *
 * For current_average, only uniformly spaced, calibrated samples from
 * one settled DSEL channel may enter a block. Caller chooses whole PWM periods;
 * neither duty nor nominal full-load current is an input to this module.
 * For irregular timer timestamps the target uses current_period below.
 */
#ifndef CURRENT_AVERAGE_H
#define CURRENT_AVERAGE_H
#include <stdbool.h>
#include <stdint.h>

/** @brief Quality of a sample or of a finished block. */
typedef enum {
    CURRENT_VALID,       /**< Measured and plausible. */
    CURRENT_UNAVAILABLE, /**< No usable value (missing, too many or invalid samples). */
    CURRENT_FAULT        /**< Driver reported a fault; dominates all other states. */
} current_quality;

/** @brief Running block, see current_average_begin(). */
typedef struct {
    uint64_t sum_ua;            /**< Sum of valid samples in microampere. */
    uint32_t samples,           /**< Samples pushed so far (valid or not). */
             expected_samples;  /**< Samples the block must contain to be valid. */
    bool active;                /**< Block started and not finished yet. */
    current_quality quality;    /**< Worst quality seen so far. */
} current_average;

/** @brief Result of a finished block. */
typedef struct {
    uint32_t mean_ua,      /**< Rounded mean in microampere (0 unless quality is VALID). */
             samples,      /**< Samples that entered the block. */
             timestamp_ms; /**< Time passed to current_average_finish(). */
    current_quality quality; /**< Quality of the block. */
} current_reading;

/**
 * @brief Starts a new block.
 * @param avg              Instance.
 * @param expected_samples Exact number of samples the block must receive (> 0).
 * @return false if @p avg is NULL or @p expected_samples is 0 (block stays inactive).
 */
bool current_average_begin(current_average *, uint32_t expected_samples);

/**
 * @brief Adds one sample to the active block.
 *
 * Any non-valid sample makes the whole block UNAVAILABLE (or FAULT); it is never
 * silently skipped. Extra samples beyond expected_samples also invalidate it.
 * @param avg         Instance.
 * @param measured_ua Calibrated current in microampere.
 * @param quality     Quality of this sample.
 */
void current_average_push(current_average *, uint32_t measured_ua, current_quality);

/**
 * @brief Finishes the block and returns its mean.
 * @param avg          Instance.
 * @param timestamp_ms Time stamp stored in the result.
 * @return Reading; quality is UNAVAILABLE if the sample count does not match.
 */
current_reading current_average_finish(current_average *, uint32_t timestamp_ms);

/** One complete timer period. Weight ADC samples by their measured time
 * intervals, including both edges. A sampling gap invalidates the block. */
typedef struct {
    uint64_t area2;
    uint32_t last_tick, count;
    uint16_t last;
    bool gap;
} current_period;
void current_period_sample(current_period *,uint32_t tick,uint16_t raw,uint32_t max_gap);
bool current_period_mean(const current_period *,uint32_t period,uint32_t max_gap,uint16_t *raw);

#endif
