#ifndef DIMMER_H
#define DIMMER_H
#include <stdbool.h>
#include <stdint.h>
#include "dimmer_config.h"
typedef enum { DIMMER_OK, DIMMER_INVALID, DIMMER_LOCKED, DIMMER_NOT_READY, DIMMER_IO_ERROR } dimmer_result;
enum { DIMMER_FAULT_OVERCURRENT=1u, DIMMER_FAULT_DRIVER=2u, DIMMER_FAULT_OUTPUT=4u };
typedef struct {
    bool on;
    uint16_t brightness; /* Last nonzero brightness (LAST), even when off. Persisted. */
    uint16_t level;      /* Brightness currently applied while on; may differ from LAST after a MAX start. */
    uint16_t low_light;
    uint32_t faults;
    bool next_down;
    bool boot_max, restore_pending;
} dimmer_channel;
typedef struct {
    bool raw, stable, pending_click, second, held, started_on, suppress;
    uint32_t raw_since, pressed_at, released_at, ramp_at;
    uint16_t ramp_start;
    bool ramp_down;
} dimmer_button;
/* Called by the single controller owner. OFF must always be attempted.
   Return OK only after the hardware accepted the request. */
typedef dimmer_result (*dimmer_apply)(void *, unsigned, bool, uint16_t);
typedef struct {
    dimmer_channel channels[DIMMER_CHANNELS];
    dimmer_button buttons[DIMMER_CHANNELS];
    dimmer_apply apply;
    void *context;
    uint32_t revision, saved_revision, changed_at;
} dimmer;
typedef struct {
    uint32_t revision;
    struct { bool on; uint16_t brightness, low_light; bool boot_max; } channels[DIMMER_CHANNELS];
} dimmer_snapshot;
void dimmer_init(dimmer *, dimmer_apply, void *);
dimmer_result dimmer_set(dimmer *, unsigned, bool, uint16_t, uint32_t);
void dimmer_trip(dimmer *, unsigned, uint32_t, uint32_t);
dimmer_result dimmer_reset_fault(dimmer *, unsigned);
void dimmer_buttons_poll(dimmer *, uint8_t pressed_mask, uint32_t now);
bool dimmer_save_due(const dimmer *, uint32_t now);
void dimmer_get_snapshot(const dimmer *, dimmer_snapshot *);
void dimmer_saved(dimmer *, uint32_t revision);
/* Startup only, outputs must already be off. Validation is atomic. */
bool dimmer_restore(dimmer *, const dimmer_snapshot *);
/* Repeatable: retries channels whose stored ON state is still pending (e.g. output NOT_READY).
   Any user command or fault cancels the pending restore. */
void dimmer_restore_try(dimmer *, uint32_t now);
dimmer_result dimmer_configure(dimmer *, unsigned, uint16_t low_light, bool boot_max, uint32_t now);
#endif
