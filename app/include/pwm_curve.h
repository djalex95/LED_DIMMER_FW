/**
 * @file pwm_curve.h
 * @brief Dimming curve (level -> PWM duty) and TIM8 timing for a PWM frequency (host testable).
 *
 * Levels are perceived brightness in 0.01 % (DIMMER_FULL_SCALE = 100 %). The CIE 1931
 * lightness curve (decision Alex 13.12.2026) maps them to the light output, i.e. the duty:
 * 1 % -> 0.11 %, 5 % -> 0.55 %, 50 % -> 18.4 %, 100 % -> 100 %. A channel can be set to
 * linear (duty = level). The PWM frequency is shared by all channels (one timer), 200..2000 Hz;
 * below 200 Hz the current measurement could miss the on-phase (decision Alex 13.12.2026).
 */
#ifndef PWM_CURVE_H
#define PWM_CURVE_H
#include <stdbool.h>
#include <stdint.h>

/** @brief Full-scale duty of pwm_curve_duty() (100 %). */
#define PWM_DUTY_FULL 65535u
/** @brief Allowed PWM frequency range and factory value, Hz. */
#define PWM_HZ_MIN 200u
#define PWM_HZ_MAX 2000u
#define PWM_HZ_DEFAULT 1000u

/**
 * @brief Duty for a level.
 * @param level  Level in 0.01 % (values above full scale count as full scale).
 * @param linear true: duty = level; false: CIE 1931 lightness curve.
 * @return Duty 0..PWM_DUTY_FULL; never 0 for a level above 0.
 */
uint16_t pwm_curve_duty(uint16_t level, bool linear);

/** @brief true if @p hz is an allowed PWM frequency. */
bool pwm_hz_valid(uint32_t hz);

/**
 * @brief Prescaler and auto-reload for a 16-bit timer: highest resolution for @p hz.
 * @param clock_hz Timer kernel clock (TIM8: 144 MHz).
 * @param hz       PWM frequency (pwm_hz_valid()).
 * @param psc      Receives the PSC register value.
 * @param arr      Receives the ARR register value (period = arr + 1 counts).
 * @return false if @p hz is not allowed (nothing written).
 */
bool pwm_timing(uint32_t clock_hz, uint32_t hz, uint16_t *psc, uint16_t *arr);

/**
 * @brief Compare value for a duty.
 * @param duty   0..PWM_DUTY_FULL.
 * @param period Counts per period (ARR + 1).
 * @return 0..period; at least 1 for a duty above 0.
 */
uint32_t pwm_ccr(uint16_t duty, uint32_t period);
#endif
