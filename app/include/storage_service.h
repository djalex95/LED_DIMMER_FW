#ifndef STORAGE_SERVICE_H
#define STORAGE_SERVICE_H
#include "settings_store.h"
#include "n2k_persistence.h"
typedef struct { uint32_t revision; store_result result; } storage_completion;
/* All APIs task context. One caller/owner per namespace. One inflight request
   per namespace, copied into static queue storage. No EEPROM access by callers. */
bool storage_service_start(void);
store_result storage_service_boot(uint8_t key,settings_value *);
bool storage_service_submit(const settings_value *,uint32_t revision);
bool storage_service_poll(uint8_t key,storage_completion *);
/* NMEA owner uses these instead of n2k_store_* / n2k_freertos_storage_task. */
store_result storage_n2k_load(n2k_settings *);
bool storage_n2k_submit(const n2k_node *);
bool storage_n2k_poll(n2k_node *,store_result *);
#endif
