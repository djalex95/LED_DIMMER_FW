/**
 * @file factory_reset.h
 * @brief Factory reset levels and the reset button at power-on (host testable, no hardware access).
 *
 * Levels (decision Alex 13.12.2026):
 * - A FACTORY_SETTINGS: everything except the power parameters (trip current, channel enabled):
 *   channel settings (LAST, low light, start option), name, NMEA 2000, BLE (PIN, security).
 * - B FACTORY_COMM: name, NMEA 2000 values, BLE (PIN, security, bonds).
 * - C FACTORY_ALL: everything.
 * A reset removes the stored records (the firmware then starts with factory values) and
 * restarts the device; the BLE task deletes the module bonds when it finds no BLE record.
 */
#ifndef FACTORY_RESET_H
#define FACTORY_RESET_H
#include <stdbool.h>
#include <stdint.h>

/** @brief Factory reset level. */
typedef enum {
    FACTORY_NONE=0,     /**< No reset. */
    FACTORY_SETTINGS=1, /**< A: all except power parameters. */
    FACTORY_COMM=2,     /**< B: name, NMEA 2000, BLE. */
    FACTORY_ALL=3       /**< C: everything. */
} factory_level;

/** @brief Hold time of the reset button at power-on, ms. */
#define FACTORY_BUTTON_HOLD_MS 10000u
/** @brief After this hold time the ERR LED starts blinking, ms. */
#define FACTORY_BUTTON_BLINK_MS 2000u
/** @brief Level of the button reset (forgotten PIN: name, NMEA 2000, BLE). */
#define FACTORY_BUTTON_LEVEL FACTORY_COMM

/**
 * @brief Settings keys removed by a level.
 * @return Bit k set = record key k (settings_store.h), 0 for FACTORY_NONE or an unknown level.
 */
uint32_t factory_reset_keys(factory_level);

/** @brief Button state machine (BTN1 held from power-on). */
typedef struct {
    bool active;   /**< Button pressed since start, hold time running. */
    bool hidden;   /**< Button hidden from the dimmer until released. */
    uint32_t since;/**< Start of the hold, ms. */
} factory_button;

/**
 * @brief Starts the state machine with the first button reading after power-on.
 * @param b       State.
 * @param pressed Button pressed at start.
 * @param now     Time in ms.
 */
void factory_button_start(factory_button *, bool pressed, uint32_t now);

/**
 * @brief Polls the button.
 * @param b       State.
 * @param pressed Current button reading.
 * @param now     Time in ms.
 * @param hide    Receives true while the dimmer must not see the button.
 * @param led     Receives the ERR LED override (true = on) while blinking, else false.
 * @return true once when the hold time is complete (execute the reset).
 */
bool factory_button_poll(factory_button *, bool pressed, uint32_t now, bool *hide, bool *led);
#endif
