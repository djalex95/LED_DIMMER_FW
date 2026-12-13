/**
 * @file device_id.h
 * @brief Serial number and default name of the device, derived from the 96-bit MCU UID.
 *
 * Serial number (SN) = CRC-32 (IEEE) over the 12 UID bytes (UID_BASE, little endian),
 * shown as 8 upper-case hex characters. Default name = "LED-Dimmer-<SN>"; the same
 * name is used for BLE advertising and as NMEA 2000 installation description 1.
 * The NMEA 2000 NAME unique number (21 bits) is the low part of the SN.
 * Plain C, host testable; reading the UID registers is up to the caller.
 */
#ifndef DEVICE_ID_H
#define DEVICE_ID_H
#include <stdbool.h>
#include <stdint.h>

/** @brief Longest device name in characters (without terminator). */
#define DEVICE_NAME_MAX 24u
/** @brief Prefix of the default name. */
#define DEVICE_NAME_PREFIX "LED-Dimmer-"
/** @brief Factory description of firmware 0.2.0 and older; treated as "no name set yet". */
#define DEVICE_NAME_LEGACY "LED Dimmer"

/**
 * @brief Serial number from the UID.
 * @param uid The three UID words (UID_BASE, +4, +8).
 * @return CRC-32 over the 12 bytes, little endian word order.
 */
uint32_t device_serial(const uint32_t uid[3]);

/**
 * @brief Serial number as text.
 * @param serial Serial number.
 * @param out    Receives 8 hex characters and the terminator.
 */
void device_serial_text(uint32_t serial, char out[9]);

/**
 * @brief Default name "LED-Dimmer-<SN>".
 * @param serial Serial number.
 * @param out    Receives the name (19 characters) and the terminator.
 */
void device_default_name(uint32_t serial, char out[DEVICE_NAME_MAX+1u]);

/**
 * @brief Checks a device name: 1..DEVICE_NAME_MAX printable ASCII characters (0x20..0x7E),
 *        no leading or trailing space.
 * @param name    Characters (not necessarily terminated).
 * @param length  Number of characters.
 * @return true if valid.
 */
bool device_name_valid(const char *name, unsigned length);

/**
 * @brief NMEA 2000 NAME unique number (21 bits) from the serial number.
 * @param serial Serial number.
 * @return serial & 0x1FFFFF.
 */
uint32_t device_n2k_unique(uint32_t serial);
#endif
