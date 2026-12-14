/**
 * @file dimmer_storage.h
 * @brief Encoding of ::dimmer_snapshot into a settings value (key SETTINGS_KEY_DIMMER, schema 2).
 *
 * Layout (17 bytes, little endian): ON state of CH1..CH4 (bits 0..3, bits 4..7
 * zero), then per channel brightness
 * (u16) and low_light (u16). Schema 1 (24 bytes: per channel on, brightness,
 * low_light, boot_max) is still read; its MAX option becomes LAST.
 */
#ifndef DIMMER_STORAGE_H
#define DIMMER_STORAGE_H
#include "dimmer.h"
#include "settings_store.h"
/** @brief Schema and length of the encoded snapshot. */
#define DIMMER_STORAGE_SCHEMA 2u
#define DIMMER_STORAGE_LENGTH 17u

/**
 * @brief Encodes a snapshot.
 * @param s Snapshot.
 * @param v Receives the settings value.
 * @return false if a level is out of range (nothing written).
 */
bool dimmer_storage_encode(const dimmer_snapshot *,settings_value *);

/**
 * @brief Decodes and validates a stored value.
 * @param v Stored value.
 * @param s Receives the snapshot (revision is 0).
 * @return false on wrong key, schema, length or any out-of-range field.
 */
bool dimmer_storage_decode(const settings_value *,dimmer_snapshot *);
#endif
