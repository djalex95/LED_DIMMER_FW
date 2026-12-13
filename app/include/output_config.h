/**
 * @file output_config.h
 * @brief Persisted output configuration (key SETTINGS_KEY_OUTPUT, schema 1).
 *
 * Layout (9 bytes, little endian): trip current of CH1..CH4 in mA (u16 each),
 * enabled mask (bit i = channel i, bits 4..7 zero).
 */
#ifndef OUTPUT_CONFIG_H
#define OUTPUT_CONFIG_H
#include "settings_store.h"
#include "dimmer_config.h"

/** @brief Record key of the output configuration. */
#define SETTINGS_KEY_OUTPUT 3u
/** @brief Schema of the encoded record (9 bytes: trip u16 x4, enabled mask). */
#define OUTPUT_CONFIG_SCHEMA 1u
/** @brief Factory trip current per channel, mA. */
#define OUTPUT_TRIP_DEFAULT_MA 5000u
/** @brief Allowed trip current range, mA (0.1 A steps). */
#define OUTPUT_TRIP_MIN_MA 500u
#define OUTPUT_TRIP_MAX_MA 6000u
#define OUTPUT_TRIP_STEP_MA 100u

/** @brief Output configuration. */
typedef struct {
    uint16_t trip_ma[DIMMER_CHANNELS]; /**< Trip current per channel, mA. */
    uint8_t enabled;                   /**< Bit i = channel i enabled. */
} output_config;

/** @brief Factory configuration: 5.0 A, all channels enabled. */
void output_config_default(output_config *);

/** @brief true if @p ma is an allowed trip current (500..6000 mA, multiple of 100). */
bool output_config_trip_valid(uint32_t ma);

/**
 * @brief Encodes a configuration.
 * @return false if a value is out of range (nothing written).
 */
bool output_config_encode(const output_config *, settings_value *);

/**
 * @brief Decodes and validates a stored configuration.
 * @return false on wrong key, schema, length or any out-of-range field.
 */
bool output_config_decode(const settings_value *, output_config *);
#endif
