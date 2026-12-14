/**
 * @file output_config.h
 * @brief Persisted output configuration (key SETTINGS_KEY_OUTPUT, schema 3).
 *
 * Layout (15 bytes, little endian): trip current of CH1..CH4 in mA (u16 each),
 * enabled mask (bit i = channel i, bits 4..7 zero), linear-curve mask (same bits;
 * 0 = CIE curve), PWM frequency in Hz (u16, 200..2000), on/off mask (same bits;
 * channel only switches, no dimming), hardware trip current of all channels in mA (u16).
 * Older schemas are still read: schema 2 (12 bytes) without the last two fields
 * (dimming, 6.0 A), schema 1 (9 bytes) also without curve and PWM (CIE, 1 kHz).
 * Every channel trip current must not exceed the hardware trip current.
 */
#ifndef OUTPUT_CONFIG_H
#define OUTPUT_CONFIG_H
#include "settings_store.h"
#include "dimmer_config.h"
#include "pwm_curve.h"

/** @brief Record key of the output configuration. */
#define SETTINGS_KEY_OUTPUT 3u
/** @brief Schema of the encoded record (15 bytes, see file header). */
#define OUTPUT_CONFIG_SCHEMA 3u
/** @brief Factory trip current per channel, mA. */
#define OUTPUT_TRIP_DEFAULT_MA 5000u
/** @brief Allowed trip current range, mA (0.1 A steps). */
#define OUTPUT_TRIP_MIN_MA 500u
#define OUTPUT_TRIP_MAX_MA 9500u
#define OUTPUT_TRIP_STEP_MA 100u
/** @brief Hardware trip current of all channels (Rev 0.6: INA301 limit via DAC), mA, 0.1 A steps.
 *  Range of the divider R66/R67 (Alex 14.12.2026); Rev 0.5 stores the value without effect. */
#define OUTPUT_HW_TRIP_MIN_MA 2500u
#define OUTPUT_HW_TRIP_MAX_MA 9500u
#define OUTPUT_HW_TRIP_DEFAULT_MA 6000u

/** @brief Output configuration. */
typedef struct {
    uint16_t trip_ma[DIMMER_CHANNELS]; /**< Trip current per channel, mA. */
    uint8_t enabled;                   /**< Bit i = channel i enabled. */
    uint8_t linear;                    /**< Bit i = channel i uses the linear curve (else CIE). */
    uint16_t pwm_hz;                   /**< PWM frequency of all channels, Hz. */
    uint8_t on_off;                    /**< Bit i = channel i only switches (ON = 100 %, no dimming). */
    uint16_t hw_trip_ma;               /**< Hardware trip current of all channels, mA. */
} output_config;

/** @brief Factory configuration: 5.0 A, all channels enabled and dimmable, CIE curve, 1 kHz, hardware 6.0 A. */
void output_config_default(output_config *);

/** @brief true if @p ma is an allowed channel trip current (500..9500 mA, multiple of 100). */
bool output_config_trip_valid(uint32_t ma);

/** @brief true if @p ma is an allowed hardware trip current (2500..9500 mA, multiple of 100). */
bool output_config_hw_trip_valid(uint32_t ma);

/** @brief true if every field is in range and no channel trip current exceeds the hardware one. */
bool output_config_valid(const output_config *);

/**
 * @brief Encodes a configuration.
 * @return false if output_config_valid() fails (nothing written).
 */
bool output_config_encode(const output_config *, settings_value *);

/**
 * @brief Decodes and validates a stored configuration.
 * @return false on wrong key, schema, length or any out-of-range field.
 */
bool output_config_decode(const settings_value *, output_config *);
#endif
