/**
 * @file status_led.h
 * @brief Heartbeat LED pattern (D17, PB15) by CAN state; pure function, host-tested.
 *
 * - Not connected (no address, CAN error or no other node acknowledging):
 *   short flash, long pause (100 ms on, 1900 ms off).
 * - Connected to a working NMEA 2000 bus: long on, short pause (800 ms on, 200 ms off).
 * The bootloader uses a double flash, so all three states stay distinguishable.
 */
#ifndef STATUS_LED_H
#define STATUS_LED_H

#include <stdbool.h>
#include <stdint.h>

#define STATUS_LED_IDLE_PERIOD_MS 2000u      /**< Period while not connected. */
#define STATUS_LED_IDLE_ON_MS 100u           /**< On time while not connected. */
#define STATUS_LED_CONNECTED_PERIOD_MS 1000u /**< Period while connected. */
#define STATUS_LED_CONNECTED_ON_MS 800u      /**< On time while connected. */

/**
 * @brief Heartbeat LED state.
 * @param connected Result of can_runtime_connected().
 * @param now Current time in ms (at the 32-bit wrap one cycle is shortened, harmless).
 * @return true = LED on.
 */
static inline bool status_led_heartbeat(bool connected, uint32_t now) {
    return connected ? (now % STATUS_LED_CONNECTED_PERIOD_MS) < STATUS_LED_CONNECTED_ON_MS
                     : (now % STATUS_LED_IDLE_PERIOD_MS) < STATUS_LED_IDLE_ON_MS;
}

#endif
