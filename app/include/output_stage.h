/**
 * @file output_stage.h
 * @brief Output stage: BTS7020 inputs, TIM8 PWM, ADC1, load current measurement and
 *        overcurrent protection of the four channels.
 *
 * Hardware (Rev 0.5): CH1 IN1_A PB8, CH2 IN0_A PB7, DEN_A PB9, DSEL_A PD2 (high = CH1);
 * CH3 IN1_B PC13, CH4 IN0_B PE2, DEN_B PC14, DSEL_B PC15 (high = CH3); PWM TIM8 CH1..CH4
 * (PB3..PB6, 1 kHz) on the low-side MOSFETs. ADC1 regular sequence VIN1, VIN2, IS_A, IS_B.
 *
 * - output_stage_apply() is the ::dimmer_apply callback of the control task. ON is only
 *   applied to a released (bring-up guard, DIMMER_BRINGUP_LOCK) and enabled channel;
 *   OFF always.
 * - The measurement task (priority 3, every OUTPUT_PERIOD_MS) converts a burst of
 *   OUTPUT_BURST sequences (about 1.2 ms, more than one PWM period) and takes mean and
 *   peak of IS_A/IS_B and the mean of VIN1/VIN2. DSEL selects which channel of a BTS
 *   the IS pin shows: with both channels of a BTS on, DSEL alternates; the period after a
 *   change is not evaluated (IS settling), so each channel is read every 4 periods.
 * - Protection: after OUTPUT_BLANK_MS from switch-on (inrush), a peak above the trip
 *   current of the channel in two readings in a row, or IS saturation, switches the
 *   channel off at once (IN low) and latches the fault via dimmer_runtime_trip().
 * - Debug builds can claim a BTS for bench tests ("load", "trace"); the task then leaves
 *   its DSEL alone and does not measure it.
 */
#ifndef OUTPUT_STAGE_H
#define OUTPUT_STAGE_H
#include <stdbool.h>
#include <stdint.h>
#include "dimmer.h"
#include "output_config.h"

/** @brief Measurement period in ms. */
#define OUTPUT_PERIOD_MS 10u
/** @brief Sequences per measurement burst. */
#define OUTPUT_BURST 32u
/** @brief Readings above the limit are ignored this long after switch-on (LED driver inrush), ms. */
#define OUTPUT_BLANK_MS 30u
/** @brief A reading is valid for this long, ms. */
#define OUTPUT_VALID_MS 200u
/** @brief IS voltage from which a reading counts as saturated (fault or overcurrent), mV. */
#define OUTPUT_IS_SATURATION_MV 3000u
/** @brief Value of a voltage or current that is not available. */
#define OUTPUT_UNKNOWN 0xFFFFu

/** @brief ADC ranks of the regular sequence (Cube, mx_adc1.c). */
enum { OUTPUT_AIN_VIN1, OUTPUT_AIN_VIN2, OUTPUT_AIN_IS_A, OUTPUT_AIN_IS_B, OUTPUT_AIN_COUNT };

/** @brief Measured current of one channel. */
typedef struct {
    uint16_t mean_ma; /**< Mean over one burst (real average with PWM), mA. */
    uint16_t peak_ma; /**< Highest sample of the burst, mA. */
    bool valid;       /**< false: no recent reading (e.g. DSEL just changed, ADC error, BTS claimed). */
} output_current;

/**
 * @brief Prepares pins and ADC (outputs off) and creates the measurement task.
 * @return false if the task could not be created.
 */
bool output_stage_start(void);

/** @brief ::dimmer_apply callback (control task only). */
dimmer_result output_stage_apply(void *context, unsigned channel, bool on, uint16_t level);

/**
 * @brief Releases the output stage of a channel until the next reset (bring-up guard).
 * @param channel Zero-based channel.
 * @return false for an invalid channel.
 */
bool output_stage_release(unsigned channel);

/** @brief Released channels (bit i = channel i); all channels in builds without bring-up guard. */
uint32_t output_stage_released(void);

/** @brief true if the build has the bring-up guard (DIMMER_BRINGUP_LOCK). */
bool output_stage_has_lock(void);

/**
 * @brief Sets the trip current of a channel (RAM; persisted by the caller).
 * @param channel Zero-based channel.
 * @param ma      OUTPUT_TRIP_MIN_MA..OUTPUT_TRIP_MAX_MA (debug builds: 1..OUTPUT_TRIP_MAX_MA).
 * @return false if out of range.
 */
bool output_stage_set_trip(unsigned channel, uint32_t ma);

/** @brief Trip current of a channel in mA. */
uint16_t output_stage_trip(unsigned channel);

/**
 * @brief Enables/disables channels (configuration "channel enabled"; RAM, persisted by the caller).
 *
 * ON of a disabled channel is answered with DIMMER_NOT_READY. The caller switches a
 * channel off before it disables it.
 * @param mask Bit i = channel i enabled.
 */
void output_stage_set_enabled(uint32_t mask);

/** @brief Enabled channels (bit i = channel i), all after start. */
uint32_t output_stage_enabled(void);

/**
 * @brief Current of a channel. An OFF channel reads 0 mA (valid).
 * @param channel Zero-based channel.
 * @param out     Receives the reading.
 */
void output_stage_current(unsigned channel, output_current *out);

/**
 * @brief Supply voltages VIN1/VIN2 (mean of the last burst).
 * @param vin1_mv Receives VIN1 in mV, OUTPUT_UNKNOWN if not measured.
 * @param vin2_mv Receives VIN2 in mV, OUTPUT_UNKNOWN if not measured.
 */
void output_stage_supply(uint16_t *vin1_mv, uint16_t *vin2_mv);

/**
 * @brief Converts the first @p ranks ranks of the sequence once (task context, any task).
 *
 * The scheduler is suspended during the conversion, so calls of different tasks never
 * interleave inside one sequence. Retries up to 3 times after an ADC overrun.
 * @param raw   Receives the raw 12-bit values.
 * @param ranks 1..OUTPUT_AIN_COUNT.
 * @return false on timeout or if the ADC is not running.
 */
bool output_stage_adc_read(uint16_t raw[OUTPUT_AIN_COUNT], unsigned ranks);

/** @brief Number of sequences repeated after an ADC overrun. */
uint32_t output_stage_adc_overruns(void);

/** @brief Raw ADC value to mV at the pin. */
uint32_t output_stage_mv(uint16_t raw);

/** @brief IS voltage in mV to load current in mA (typical kILIS, R_SENSE). */
uint32_t output_stage_is_ma(uint32_t mv);

/** @brief VINx_ADC pin voltage in mV to supply voltage in mV. */
uint32_t output_stage_vin_mv(uint32_t mv);

#if defined(DIMMER_DEBUG_UART) && DIMMER_DEBUG_UART
/**
 * @brief Debug console: claims BTS @p bts (0 = A, 1 = B) for a bench test, or gives it back.
 *
 * While claimed, the measurement task neither changes DSEL of this BTS nor measures or
 * supervises it; the caller supervises the channels it switches itself.
 * @param bts   0 = BTS A (CH1/CH2), 1 = BTS B (CH3/CH4).
 * @param claim true = claim, false = release.
 */
void output_stage_debug_claim(unsigned bts, bool claim);
#endif
#endif
