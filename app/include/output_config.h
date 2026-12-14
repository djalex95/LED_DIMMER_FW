/**
 * @file output_config.h
 * @brief Persisted output configuration (key SETTINGS_KEY_OUTPUT, schema 4).
 *
 * Layout (50 bytes, little endian): trip current of CH1..CH4 in mA (u16 each),
 * masks byte (bits 0..3 enabled, bits 4..7 linear curve; bit i / 4+i = channel i),
 * flags byte (bits 0..3: channel only switches, bit 7: start option "stay off",
 * bits 4..6 zero), then the names
 * of CH1..CH4 with OUTPUT_NAME_MAX bytes each (UTF-8, padded with 0).
 * Not stored: the PWM frequency (always PWM_HZ_DEFAULT after a start) and the
 * hardware trip current, which follows the channels (output_config_hw_trip()).
 * Older schemas are still read (their PWM and hardware fields are ignored):
 * 3 (15 bytes), 2 (12 bytes, dimming), 1 (9 bytes, also CIE). Names are empty then.
 */
#ifndef OUTPUT_CONFIG_H
#define OUTPUT_CONFIG_H
#include "settings_store.h"
#include "dimmer_config.h"
#include "pwm_curve.h"

/** @brief Record key of the output configuration. */
#define SETTINGS_KEY_OUTPUT 3u
/** @brief Schema of the encoded record (50 bytes, see file header). */
#define OUTPUT_CONFIG_SCHEMA 4u
/** @brief Longest channel name, bytes (UTF-8, without terminating 0). */
#define OUTPUT_NAME_MAX 10u
/** @brief Factory trip current per channel, mA. */
#define OUTPUT_TRIP_DEFAULT_MA 5000u
/** @brief Allowed trip current range, mA (0.1 A steps). */
#define OUTPUT_TRIP_MIN_MA 500u
#define OUTPUT_TRIP_MAX_MA 9500u
#define OUTPUT_TRIP_STEP_MA 100u
/** @brief Hardware trip current of all channels (Rev 0.6: INA301 limit via DAC): highest channel
 *  trip current + OUTPUT_HW_TRIP_MARGIN_MA, limited to the range of the divider R66/R67
 *  (Alex 14.12.2026). Rev 0.5 has no hardware threshold; the value is only shown. */
#define OUTPUT_HW_TRIP_MIN_MA 2500u
#define OUTPUT_HW_TRIP_MAX_MA 9500u
#define OUTPUT_HW_TRIP_MARGIN_MA 1000u

/** @brief Output configuration. */
typedef struct {
    uint16_t trip_ma[DIMMER_CHANNELS]; /**< Trip current per channel, mA. */
    uint8_t enabled;                   /**< Bit i = channel i enabled. */
    uint8_t linear;                    /**< Bit i = channel i uses the linear curve (else CIE). */
    uint16_t pwm_hz;                   /**< PWM frequency of all channels, Hz. Not stored. */
    uint8_t on_off;                    /**< Bit i = channel i only switches (ON = 100 %, no dimming). */
    bool start_off;                    /**< Start option of all channels: stay off after a start (else restore with LAST). */
    char names[DIMMER_CHANNELS][OUTPUT_NAME_MAX+1u]; /**< Channel names, 0-terminated, "" = none. */
} output_config;

/** @brief Factory configuration: 5.0 A, all channels enabled and dimmable, CIE curve, 1 kHz, start LAST, no names. */
void output_config_default(output_config *);

/** @brief Hardware trip current: highest channel trip + 1 A, limited to 2500..9500 mA. */
uint16_t output_config_hw_trip(const output_config *);

/** @brief true if @p name (@p length bytes, no 0 inside) is an allowed channel name (0..OUTPUT_NAME_MAX bytes, no control characters). */
bool output_config_name_valid(const char *name, unsigned length);

/** @brief true if @p ma is an allowed channel trip current (500..9500 mA, multiple of 100). */
bool output_config_trip_valid(uint32_t ma);

/** @brief true if every stored field is in range (masks, trip currents, names). */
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
