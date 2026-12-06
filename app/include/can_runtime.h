/**
 * @file can_runtime.h
 * @brief FreeRTOS task that runs FDCAN1, the NMEA 2000 node and the CAN bridge.
 */
#ifndef CAN_RUNTIME_H
#define CAN_RUNTIME_H
#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Creates the CAN task and its queues. Call once after the dimmer runtime started.
 * @return false if the task or a queue could not be created.
 */
bool can_runtime_start(void);

/**
 * @brief Reports a persistent CAN problem (start failed, bus-off, no address).
 * @return true while the CAN side is in error; used for the ERR LED.
 */
bool can_runtime_error(void);

/**
 * @brief Reports recent bus activity for the activity LED.
 * @param now Current time in ms.
 * @return true if a frame was received or sent shortly before @p now.
 */
bool can_runtime_activity(uint32_t now);
#endif
