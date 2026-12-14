/**
 * @file dimmer.h
 * @brief Hardware-independent state machine of the four dimmer channels.
 *
 * Holds per-channel state (on/off, LAST brightness, applied level, low-light,
 * start option, faults), evaluates the push buttons (short = toggle with LAST,
 * long from OFF = low-light, double click = 100 %, hold while ON = dim with
 * alternating direction) and tracks when settings must be saved (10 s after the
 * last change). Outputs are switched only through the dimmer_apply callback.
 *
 * Brightness unit: 0.01 % (DIMMER_FULL_SCALE = 100 %).
 * Not thread safe: a single owner (dimmer_runtime.c) calls all functions.
 */
#ifndef DIMMER_H
#define DIMMER_H
#include <stdbool.h>
#include <stdint.h>
#include "dimmer_config.h"

/** @brief Result of a dimmer operation. */
typedef enum {
    DIMMER_OK,        /**< Done; hardware accepted the request. */
    DIMMER_INVALID,   /**< Parameter out of range. */
    DIMMER_LOCKED,    /**< Channel has a latched fault; reset it first. */
    DIMMER_NOT_READY, /**< Output not ready yet (e.g. during start); retry later. */
    DIMMER_IO_ERROR   /**< Hardware rejected the request. */
} dimmer_result;

/** @brief Fault bits in dimmer_channel::faults. */
enum {
    DIMMER_FAULT_OVERCURRENT=1u, /**< Overcurrent trip. */
    DIMMER_FAULT_DRIVER=2u,      /**< High-side driver reported a fault. */
    DIMMER_FAULT_OUTPUT=4u       /**< Switching the output failed. */
};

/** @brief State of one channel. */
typedef struct {
    bool on;             /**< Output switched on. */
    uint16_t brightness; /**< Last nonzero brightness (LAST), even when off. Persisted. */
    uint16_t level;      /**< Brightness currently applied while on; may differ from LAST after a MAX start. */
    uint16_t low_light;  /**< Level used by a long press from OFF. Persisted. */
    uint32_t faults;     /**< Latched DIMMER_FAULT_* bits; nonzero locks the channel. */
    bool next_down;      /**< Direction of the next hold-to-dim ramp. */
    bool boot_max,       /**< Start option: true = start with 100 % (MAX), false = LAST. Persisted. */
         restore_pending,/**< Stored ON state still has to be applied after start. */
         on_off;         /**< Channel only switches: ON = 100 %, buttons toggle (dimmer_set_on_off()). */
} dimmer_channel;

/** @brief Debounce and gesture state of one push button. */
typedef struct {
    bool raw,           /**< Last raw input. */
         stable,        /**< Debounced state. */
         pending_click, /**< Short click seen, waiting whether a second one follows. */
         second,        /**< Current press is the second press of a double click. */
         held,          /**< Hold time reached for the current press. */
         started_on,    /**< Channel was on when the current press started. */
         suppress;      /**< Ignore the rest of the current press (already handled). */
    uint32_t raw_since,  /**< Time of the last raw change (debounce). */
             pressed_at, /**< Time of the debounced press. */
             released_at,/**< Time of the debounced release. */
             ramp_at;    /**< Start time of the dimming ramp. */
    uint16_t ramp_start; /**< Level at ramp start. */
    bool ramp_down;      /**< Direction of the running ramp. */
} dimmer_button;

/**
 * @brief Switches one output in hardware.
 *
 * Called by the single controller owner. OFF must always be attempted.
 * Return OK only after the hardware accepted the request.
 * @param context    dimmer::context.
 * @param channel    Zero-based channel.
 * @param on         Requested state.
 * @param brightness Level in 0.01 % (ignored when off).
 * @return DIMMER_OK, DIMMER_NOT_READY or DIMMER_IO_ERROR.
 */
typedef dimmer_result (*dimmer_apply)(void *, unsigned, bool, uint16_t);

/** @brief Complete dimmer state. */
typedef struct {
    dimmer_channel channels[DIMMER_CHANNELS]; /**< Channel states. */
    dimmer_button buttons[DIMMER_CHANNELS];   /**< Button states, one per channel. */
    dimmer_apply apply;                        /**< Hardware callback. */
    void *context;                             /**< Passed to apply. */
    uint32_t revision,       /**< Incremented on every persisted change. */
             saved_revision, /**< Revision confirmed by dimmer_saved(). */
             changed_at;     /**< Time of the last persisted change (save delay). */
} dimmer;

/** @brief Persisted part of the state, as written to the settings store. */
typedef struct {
    uint32_t revision; /**< dimmer::revision at the time of the snapshot. */
    struct {
        bool on;             /**< ON state to restore at start. */
        uint16_t brightness, /**< LAST brightness. */
                 low_light;  /**< Low-light level. */
        bool boot_max;       /**< Start option MAX. */
    } channels[DIMMER_CHANNELS];
} dimmer_snapshot;

/**
 * @brief Initializes all channels: OFF, LAST = 100 %, low-light = 5 %.
 *
 * OFF is applied to every output; if that fails the channel starts with
 * DIMMER_FAULT_OUTPUT latched.
 * @param d       Instance.
 * @param apply   Hardware callback.
 * @param context Passed to @p apply.
 */
void dimmer_init(dimmer *, dimmer_apply, void *);

/**
 * @brief Switches a channel and/or sets its brightness (CAN, BLE).
 * @param d          Instance.
 * @param channel    Zero-based channel.
 * @param on         Requested state.
 * @param brightness Level in 0.01 % (DIMMER_MIN_LIGHT..DIMMER_FULL_SCALE); 0 is only
 *                   allowed with on=false and keeps LAST. A nonzero level becomes LAST.
 * @param now        Current time in ms.
 * @return Result; switching on a channel with latched faults returns DIMMER_LOCKED.
 *         A failed OFF latches DIMMER_FAULT_OUTPUT.
 */
dimmer_result dimmer_set(dimmer *, unsigned, bool, uint16_t, uint32_t);

/**
 * @brief Latches a fault and switches the channel off.
 * @param d       Instance.
 * @param channel Zero-based channel.
 * @param faults  DIMMER_FAULT_* bits to latch.
 * @param now     Current time in ms.
 */
void dimmer_trip(dimmer *, unsigned, uint32_t, uint32_t);

/**
 * @brief Clears the latched faults of a channel. Clearing never switches a channel on.
 *
 * OFF is applied again first; the faults are cleared only if that succeeded.
 * @param d       Instance.
 * @param channel Zero-based channel.
 * @return DIMMER_OK, DIMMER_INVALID (bad channel or channel on) or the error of the OFF request.
 */
dimmer_result dimmer_reset_fault(dimmer *, unsigned);

/**
 * @brief Evaluates the push buttons; call every DIMMER_CONTROL_TICK_MS.
 * @param d            Instance.
 * @param pressed_mask Bit n set = button of channel n pressed (raw, not debounced).
 * @param now          Current time in ms.
 */
void dimmer_buttons_poll(dimmer *, uint8_t pressed_mask, uint32_t now);

/**
 * @brief Tells whether unsaved changes are older than DIMMER_SAVE_DELAY_MS.
 * @param d   Instance.
 * @param now Current time in ms.
 * @return true if a snapshot should be written now.
 */
bool dimmer_save_due(const dimmer *, uint32_t now);

/**
 * @brief Copies the persisted part of the state.
 * @param d   Instance.
 * @param out Receives the snapshot (including the current revision).
 */
void dimmer_get_snapshot(const dimmer *, dimmer_snapshot *);

/**
 * @brief Confirms that a snapshot was stored.
 * @param d        Instance.
 * @param revision Revision of the stored snapshot.
 */
void dimmer_saved(dimmer *, uint32_t revision);

/**
 * @brief Loads a stored snapshot.
 *
 * Startup only, outputs must already be off. Validation is atomic: on any
 * invalid value nothing is changed.
 * @param d Instance.
 * @param s Snapshot to load.
 * @return true if the snapshot was valid and taken over.
 */
bool dimmer_restore(dimmer *, const dimmer_snapshot *);

/**
 * @brief Applies the restored ON states.
 *
 * Repeatable: retries channels whose stored ON state is still pending (e.g. output NOT_READY).
 * Any user command or fault cancels the pending restore.
 * @param d   Instance.
 * @param now Current time in ms.
 */
void dimmer_restore_try(dimmer *, uint32_t now);

/**
 * @brief Selects on/off operation of a channel (configuration, not part of the snapshot).
 *
 * On/off: ON always applies 100 % (LAST is kept for a return to dimming), every
 * button press toggles at once (no hold-to-dim, no low-light). An ON channel
 * follows immediately: 100 % when switched to on/off, LAST when switched back.
 * @param d       Instance.
 * @param channel Zero-based channel.
 * @param on_off  true = on/off, false = dimming.
 * @param now     Current time in ms.
 * @return DIMMER_OK, DIMMER_INVALID or the error of re-applying an ON channel.
 */
dimmer_result dimmer_set_on_off(dimmer *, unsigned, bool, uint32_t);

/**
 * @brief Sets low-light level and start option of a channel.
 * @param d         Instance.
 * @param channel   Zero-based channel.
 * @param low_light Low-light level in 0.01 % (DIMMER_MIN_LIGHT..DIMMER_FULL_SCALE).
 * @param boot_max  true = start with MAX, false = start with LAST.
 * @param now       Current time in ms.
 * @return DIMMER_OK or DIMMER_INVALID.
 */
dimmer_result dimmer_configure(dimmer *, unsigned, uint16_t low_light, bool boot_max, uint32_t now);
#endif
