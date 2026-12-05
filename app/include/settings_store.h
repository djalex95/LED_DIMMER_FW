#ifndef SETTINGS_STORE_H
#define SETTINGS_STORE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define SETTINGS_CAPACITY 512u
#define SETTINGS_VALUE_MAX 192u
#define SETTINGS_KEYS 4u
#define SETTINGS_KEY_DIMMER 1u
#define SETTINGS_KEY_N2K 2u
typedef enum { STORE_OK, STORE_EMPTY, STORE_CORRUPT, STORE_UNSUPPORTED, STORE_IO_ERROR, STORE_NOT_FOUND, STORE_INVALID, STORE_FULL, STORE_NOT_READY } store_result;
typedef struct {
    void *context;
    bool (*read)(void *,uint16_t,uint8_t *,size_t);
    bool (*write)(void *,uint16_t,const uint8_t *,size_t);
} settings_io;
typedef struct { uint8_t key, schema; uint16_t length; uint8_t data[SETTINGS_VALUE_MAX]; } settings_value;
typedef struct {
    settings_io io;
    settings_value values[SETTINGS_KEYS];
    uint32_t generation;
    int active_slot;
    bool writable;
} settings_store;
store_result settings_open(settings_store *, settings_io);
store_result settings_get(const settings_store *,uint8_t key,settings_value *);
/* Single owner only. Synchronous physical commit. On failure reopen before
   retry because a failed acknowledgement may still have committed data. */
store_result settings_put(settings_store *, const settings_value *);
uint32_t settings_crc32(const uint8_t *,size_t);
#endif
