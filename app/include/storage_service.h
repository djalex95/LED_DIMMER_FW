/**
 * @file storage_service.h
 * @brief Asynchronous access to the settings store for the dimmer and the NMEA 2000 node.
 *
 * A dedicated storage task owns the EEPROM. Clients read the values loaded at
 * start (storage_service_boot()) and submit writes that complete later
 * (storage_service_poll()).
 */
#ifndef STORAGE_SERVICE_H
#define STORAGE_SERVICE_H
#include "settings_store.h"
#include "n2k_persistence.h"
/** @brief Completion of a write request: revision passed at submit and the store result. */
typedef struct { uint32_t revision; store_result result; } storage_completion;
/* All APIs task context. One caller/owner per namespace. One inflight request
   per namespace, copied into static queue storage. No EEPROM access by callers. */
/**
 * @brief Creates the storage task and queues. Call once before the scheduler starts.
 * @return false if already started or creation failed.
 */
bool storage_service_start(void);
/**
 * @brief Returns the value stored for @p key at start.
 * @param key SETTINGS_KEY_DIMMER or SETTINGS_KEY_N2K.
 * @param out Receives the value.
 * @return STORE_NOT_READY until the task opened the store, then STORE_OK, STORE_NOT_FOUND or the open error.
 */
store_result storage_service_boot(uint8_t key,settings_value *);
/**
 * @brief Queues a write. The value is validated first.
 * @param value    Record to write (copied).
 * @param revision Returned unchanged in the completion.
 * @return false if invalid, a request of this client is still inflight, or the store is unusable.
 */
bool storage_service_submit(const settings_value *,uint32_t revision);
/**
 * @brief Fetches the completion of the inflight write of a client.
 * @param key Client key.
 * @param out Receives the completion.
 * @return true if a completion was available (the client may submit again).
 */
bool storage_service_poll(uint8_t key,storage_completion *);
/* Factory reset: removes the records of @p key_mask (bit k = key k, factory_reset_keys()) and
   restarts the MCU from the storage task. Further writes are refused from the call on.
   Returns false if not possible (store not usable, reset already queued). If the removal fails
   the device keeps running; storage_service_factory_result() then reports the error. */
bool storage_service_factory_reset(uint32_t key_mask);
store_result storage_service_factory_result(void);
/** @brief true if writes are possible (store opened OK or blank, no factory reset queued). */
bool storage_service_writable(void);
/* NMEA owner uses these instead of n2k_store_* / n2k_freertos_storage_task. */
/** @brief Loads the stored NMEA 2000 settings. @return STORE_OK, STORE_CORRUPT or a storage_service_boot() result. */
store_result storage_n2k_load(n2k_settings *);
/** @brief Submits a snapshot of the node settings. @return true if queued. */
bool storage_n2k_submit(const n2k_node *);
/** @brief Polls the N2K write; on success marks the revision as saved in the node. @return true if completed. */
bool storage_n2k_poll(n2k_node *,store_result *);
#endif
