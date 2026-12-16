/**
 * @file settings_store.h
 * @brief Power-fail safe key/value store for small settings records (EEPROM A/B slots).
 *
 * Each record has a key, a schema number and up to SETTINGS_VALUE_MAX bytes.
 * Storage layout and commit order: see settings_store.c.
 */
#ifndef SETTINGS_STORE_H
#define SETTINGS_STORE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/** @brief Bytes used in the EEPROM (two slots of 256 bytes). */
#define SETTINGS_CAPACITY 512u
/** @brief Maximum data length of one record. */
#define SETTINGS_VALUE_MAX 192u
/** @brief Maximum number of records. */
#define SETTINGS_KEYS 4u
/** @brief Record key of the dimmer settings (dimmer_storage.h). */
#define SETTINGS_KEY_DIMMER 1u
/** @brief Record key of the NMEA 2000 settings (address, instances; n2k_persistence.h). */
#define SETTINGS_KEY_N2K 2u
/** @brief Result of a store operation: OK, EMPTY (blank EEPROM), CORRUPT, UNSUPPORTED (newer format),
 *  IO_ERROR, NOT_FOUND (key missing), INVALID (bad argument), FULL, NOT_READY (store not writable). */
typedef enum { STORE_OK, STORE_EMPTY, STORE_CORRUPT, STORE_UNSUPPORTED, STORE_IO_ERROR, STORE_NOT_FOUND, STORE_INVALID, STORE_FULL, STORE_NOT_READY } store_result;
/** @brief EEPROM access: read/write @p len bytes at a byte offset; return false on error. */
typedef struct {
    void *context;
    bool (*read)(void *,uint16_t,uint8_t *,size_t);
    bool (*write)(void *,uint16_t,const uint8_t *,size_t);
} settings_io;
/** @brief One record: key (!= 0), schema (!= 0), length and data. */
typedef struct { uint8_t key, schema; uint16_t length; uint8_t data[SETTINGS_VALUE_MAX]; } settings_value;
/** @brief Store instance: cached records of the active slot. */
typedef struct {
    settings_io io;
    settings_value values[SETTINGS_KEYS];
    uint32_t generation;
    int active_slot;
    bool writable;
    bool refresh_backup;
} settings_store;
/**
 * @brief Reads both slots and loads the newest valid one.
 * @param s  Store instance (overwritten).
 * @param io EEPROM access functions.
 * @return STORE_OK, STORE_EMPTY (blank, writable), STORE_CORRUPT, STORE_UNSUPPORTED or STORE_IO_ERROR.
 */
store_result settings_open(settings_store *, settings_io);
/**
 * @brief Copies a loaded record.
 * @param s   Store.
 * @param key Record key.
 * @param out Receives the record.
 * @return STORE_OK, STORE_NOT_FOUND or STORE_INVALID.
 */
store_result settings_get(const settings_store *,uint8_t key,settings_value *);
/* Single owner only. Synchronous physical commit. On failure reopen before
   retry because a failed acknowledgement may still have committed data. */
/**
 * @brief Writes or replaces a record (no write if the content is unchanged).
 * @param s     Store.
 * @param value Record to store.
 * @return STORE_OK, STORE_INVALID, STORE_NOT_READY, STORE_FULL or STORE_IO_ERROR.
 */
store_result settings_refresh(settings_store *s);
store_result settings_put(settings_store *, const settings_value *);
/**
 * @brief Removes records (factory reset); no write if none of them is stored.
 * @param s        Store.
 * @param key_mask Bit k set = remove the record with key k (keys 1..31).
 * @return STORE_OK, STORE_INVALID, STORE_NOT_READY or STORE_IO_ERROR.
 */
store_result settings_remove(settings_store *, uint32_t key_mask);
/**
 * @brief CRC-32 (IEEE) used for the slot check.
 * @param data Data.
 * @param len  Length in bytes.
 * @return CRC value.
 */
uint32_t settings_crc32(const uint8_t *,size_t);
#endif
