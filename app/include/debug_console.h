/**
 * @file debug_console.h
 * @brief Debug UART console for hardware bring-up (USART2 on J11, 115200 8N1).
 *
 * Only included in a Debug configuration with DIMMER_DEBUG_UART enabled.
 * DIMMER_RELEASE always suppresses the console, including in the Cube preset.
 * Output is queued in a RAM ring buffer and sent by the USART2 interrupt, so a
 * slow or missing terminal never blocks a task. Commands: see docs/DEBUG_UART.md.
 */
#ifndef DEBUG_CONSOLE_H
#define DEBUG_CONSOLE_H
#include <stdbool.h>

#if defined(DIMMER_DEBUG_UART) && DIMMER_DEBUG_UART
#if defined(DIMMER_RELEASE)
#error "DIMMER_DEBUG_UART must not be enabled in a release build"
#endif
/**
 * @brief Starts the console task (priority 1). Call before vTaskStartScheduler().
 *
 * The console must never stop the device: on failure the firmware runs without it.
 * @return true if the task was created.
 */
bool debug_console_start(void);
#endif
#endif
