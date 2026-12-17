/**
 * @file dimmer_storage.h
 * @brief Schema 3: on mask, four LE16 brightness values and one LE16 Low-Light.
 * Read schemas 1 and 2. Keep schema 2 for mixed legacy levels until explicitly unified.
 */
#ifndef DIMMER_STORAGE_H
#define DIMMER_STORAGE_H
#include "dimmer.h"
#include "settings_store.h"
/** @brief Schema and length of the encoded snapshot. */
#define DIMMER_STORAGE_SCHEMA 3u
#define DIMMER_STORAGE_LENGTH 11u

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
