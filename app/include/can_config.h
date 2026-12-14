/**
 * @file can_config.h
 * @brief Compile-time NMEA 2000 identity and queue sizes of the dimmer.
 */
#ifndef CAN_CONFIG_H
#define CAN_CONFIG_H
/* Development identity, matching the companion Cerbo driver's namespace.
   These defaults are NOT an assigned manufacturer/unique product identity.
   Override both for deployment; explicitly unique 21-bit IDs per device. */
#ifndef DIMMER_CAN_MANUFACTURER
/** @brief NMEA 2000 manufacturer code (11 bit). Development value, override for deployment. */
#define DIMMER_CAN_MANUFACTURER 2042u
#endif
#ifndef DIMMER_CAN_UNIQUE_NUMBER
/** @brief NAME unique number (21 bit). 0: UID hash for bench tests, not guaranteed unique. */
#define DIMMER_CAN_UNIQUE_NUMBER 0u /* 0: UID hash for bench tests, not guaranteed unique. */
#endif
/** @brief Source address tried first during address claim. */
#define DIMMER_CAN_PREFERRED_ADDRESS 40u
#ifndef DIMMER_CAN_MEASURE_MS
/** @brief Period of the PGN 65280 current report per channel in ms (0: off). */
#define DIMMER_CAN_MEASURE_MS 1000u
/** 126996 Load Equivalency Number (50 mA steps): 1, the board is not powered from the bus (Alex 14.12.2026). */
#define DIMMER_N2K_LEN 1u
#endif
#ifndef DIMMER_CAN_VIN_CH12
/** @brief Supply input (1: VIN1, 2: VIN2) of CH1/CH2; CH3/CH4 use the other one.
 *  Rev 0.5: Q1 (CH1/CH2) is supplied from V_IN_B = VIN2_ADC. */
#define DIMMER_CAN_VIN_CH12 2u
#endif
/** @brief Depth of the CAN receive queue between ISR and CAN task (frames). */
#define DIMMER_CAN_RX_DEPTH 128u
#endif
