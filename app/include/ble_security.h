/**
 * @file ble_security.h
 * @brief Persisted BLE security settings (key SETTINGS_KEY_BLE, schema 2): pairing PIN and RF_SecFlags.
 *
 * AES-KWP (16 bytes), plaintext layout (8 bytes): PIN as 6 ASCII digits, RF_SecFlags of the Proteus-IV, pending bond deletion (0 or 1).
 * Without a stored record the factory values apply (PIN 123456, static passkey).
 */
#ifndef BLE_SECURITY_H
#define BLE_SECURITY_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "settings_store.h"

/** @brief Record key of the BLE security settings. */
#define SETTINGS_KEY_BLE 4u
/** @brief Schema of the encoded record. */
#define BLE_SECURITY_SCHEMA 2u
/** @brief Encoded length in bytes. */
#define BLE_SECURITY_ENCODED_SIZE 16u
void ble_security_init(const uint8_t key[16]);
bool ble_security_keyed(void);
/** @brief Digits of the pairing PIN (Proteus RF_StaticPasskey). */
#define BLE_PIN_LENGTH 6u
/** @brief Factory PIN (decision Alex 13.12.2026; may change in later firmware). */
#define BLE_PIN_DEFAULT "123456"
/** @brief RF_SecFlags: no security (development only). */
#define BLE_SECFLAGS_NONE 0u
/** @brief RF_SecFlags: static passkey, minimum level L4 (authenticated LE Secure Connections). */
#define BLE_SECFLAGS_STATIC_PIN 5u
/** @brief Factory RF_SecFlags. */
#define BLE_SECFLAGS_DEFAULT BLE_SECFLAGS_STATIC_PIN
/** @brief Highest RF_SecFlags value of the Proteus-IV. */
#define BLE_SECFLAGS_MAX 9u

/** @brief BLE security settings. */
typedef struct {
    char pin[BLE_PIN_LENGTH+1u]; /**< PIN, 6 digits, NUL-terminated. */
    uint8_t secflags;            /**< Proteus RF_SecFlags (0..9). */
    bool unbond_pending; /**< Persist until the module confirms deletion. */
} ble_security;

/** Only an empty store or an absent key authorizes initial provisioning. */
bool ble_security_load(store_result, const settings_value *, ble_security *);
/** Commit first. Keep the active settings unchanged on storage errors. */
typedef store_result (*ble_security_write)(const settings_value *);
store_result ble_security_commit(ble_security *active, const ble_security *next, ble_security_write write);

/** @brief Factory values: PIN 123456, static passkey. */
void ble_security_default(ble_security *);

/** @brief true if @p pin has exactly 6 ASCII digits (@p length bytes, no terminator needed). */
bool ble_security_pin_valid(const char *pin, size_t length);

/** @brief true if the PIN equals the factory PIN. */
bool ble_security_pin_is_default(const ble_security *);

/**
 * @brief Encodes the settings.
 * @return false if a value is invalid (nothing written).
 */
bool ble_security_encode(const ble_security *, settings_value *);

/**
 * @brief Decodes and validates a stored record.
 * @return false on wrong key, schema, length or content.
 */
bool ble_security_decode(const settings_value *, ble_security *);
#endif
