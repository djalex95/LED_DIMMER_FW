/**
 * @file dimmer_storage.h
 * @brief Encoding of ::dimmer_snapshot into a settings value (key SETTINGS_KEY_DIMMER, schema 1).
 *
 * Layout: 4 channels x 6 bytes = 24 bytes, little endian:
 * on (0/1), brightness (u16), low_light (u16), boot_max (0/1).
 */
#ifndef DIMMER_STORAGE_H
#define DIMMER_STORAGE_H
#include "dimmer.h"
#include "settings_store.h"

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
