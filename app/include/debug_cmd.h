/**
 * @file debug_cmd.h
 * @brief Parser for the debug UART command line (pure C, host-tested).
 *
 * Commands (case-insensitive, separated by blanks, channel numbers 1..4 as printed
 * on the board): help, stat, adc, bts, ch <n> <0..100|off>, pwm <n> <0..100>,
 * pwm off, diag <n>, diag off, mon <0|100..10000>, log <on|off>, reset.
 * See docs/DEBUG_UART.md.
 */
#ifndef DEBUG_CMD_H
#define DEBUG_CMD_H
#include <stdbool.h>
#include <stdint.h>

/** @brief Kind of a parsed command line. */
typedef enum {
    DEBUG_CMD_EMPTY,   /**< Blank line: do nothing. */
    DEBUG_CMD_HELP,    /**< help, ?: list the commands. */
    DEBUG_CMD_STAT,    /**< stat: version, uptime, storage, CAN counters, channels. */
    DEBUG_CMD_ADC,     /**< adc: raw values of IS_A, IS_B, VIN1, VIN2. */
    DEBUG_CMD_BTS,     /**< bts: BTS7020 pin states (IN, DEN, DSEL) and IS values. */
    DEBUG_CMD_CH,      /**< ch: switch a channel through the dimmer (bring-up guard applies). */
    DEBUG_CMD_PWM,     /**< pwm: raw TIM8 duty, BTS stays off (channel = -1: all off). */
    DEBUG_CMD_DIAG,    /**< diag: DEN/DSEL for the IS reading of a channel (channel = -1: DEN off). */
    DEBUG_CMD_MON,     /**< mon: periodic status line every value ms (0 = off). */
    DEBUG_CMD_LOG,     /**< log: event output on (value 1) or off (value 0). */
    DEBUG_CMD_RESET,   /**< reset: software reset. */
    DEBUG_CMD_UNKNOWN, /**< Unknown command word. */
    DEBUG_CMD_BAD_ARGS /**< Known command, wrong or missing arguments. */
} debug_cmd_kind;

/** @brief Parsed command. */
typedef struct {
    debug_cmd_kind kind; /**< What to do. */
    int channel;         /**< Zero-based channel 0..3, or -1 for "off"/"all". */
    uint32_t value;      /**< ch/pwm: percent 0..100; mon: period in ms; log: 0/1. */
} debug_cmd;

/** @brief Longest accepted command line without terminator. */
#define DEBUG_CMD_MAX_LINE 48u

/**
 * @brief Parses one command line.
 * @param line NUL-terminated text without line end (may be NULL: EMPTY).
 * @param out  Receives the result; kind is always set.
 * @return true for an executable command (not EMPTY, UNKNOWN or BAD_ARGS).
 */
bool debug_cmd_parse(const char *line, debug_cmd *out);
#endif
