/**
 * @file debug_cmd.h
 * @brief Parser for the debug UART command line (pure C, host-tested).
 *
 * Commands (case-insensitive, separated by blanks, channel numbers 1..4 as printed
 * on the board): help, stat, adc, bts, ch <n> <0..100|off>, pwm <n> <0..100>,
 * pwm off, diag <n>, diag off, mon <0|100..10000>, log <on|off>, reset,
 * ble, ble on, ble off, ble state, load <n> <0..100> [max_mA], load off,
 * unlock <n> [max_mA], trace <n> [ms] [us], ble unbond, ble secflags <0..9>,
 * ble pin <6 digits>, factory reset <a|b|c>, freq <200..2000>, curve <n> <cie|lin|switch>,
 * hwtrip, start <last|off>, name <n> [text].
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
    DEBUG_CMD_BLE,     /**< ble: BLE driver state, module restart (value: DEBUG_BLE_*). */
    DEBUG_CMD_LOAD,    /**< load: bench load test of one channel (BTS + PWM), channel = -1: off. */
    DEBUG_CMD_UNLOCK,  /**< unlock: release the output stage of one channel until reset (limit = new trip current, 0 = keep). */
    DEBUG_CMD_TRACE,   /**< trace: fast IS recording of one channel (value = duration ms, limit = sample interval us). */
    DEBUG_CMD_FACTORY, /**< factory reset <a|b|c>: factory reset, value = level 1..3 (factory_reset.h). */
    DEBUG_CMD_FREQ,    /**< freq <200..2000>: PWM frequency in Hz (value), not stored (1 kHz after a start). */
    DEBUG_CMD_CURVE,   /**< curve <n> <cie|lin|switch>: channel function (value 0 CIE, 1 linear, 2 on/off), stored. */
    DEBUG_CMD_HWTRIP,  /**< hwtrip: show the hardware trip current (follows the channel trip currents). */
    DEBUG_CMD_START,   /**< start <last|off>: start option of all channels (value 0 last state, 1 stay off), stored. */
    DEBUG_CMD_NAME,    /**< name <n> [text]: name of channel n (text, up to DEBUG_NAME_MAX characters; none = delete), stored. */
    DEBUG_CMD_DSEL,    /**< dsel <n>|auto: hold DSEL of the BTS on channel n (channel = -1: automatic alternation). */
    DEBUG_CMD_UNKNOWN, /**< Unknown command word. */
    DEBUG_CMD_BAD_ARGS /**< Known command, wrong or missing arguments. */
} debug_cmd_kind;

/** @brief Sub-commands of "ble" (debug_cmd::value). */
enum {
    DEBUG_BLE_STATUS = 0, /**< ble: driver state, link, counters and pin levels. */
    DEBUG_BLE_RESET = 1,  /**< ble reset: restart the module (reset pulse, name check). */
    DEBUG_BLE_UNBOND = 2, /**< ble unbond: delete all bonds stored in the module. */
    DEBUG_BLE_SECFLAGS = 3, /**< ble secflags <0..9>: write RF_SecFlags (debug_cmd::limit). */
    DEBUG_BLE_PIN = 4      /**< ble pin <6 digits>: new pairing PIN (debug_cmd::limit, print with %06lu). */
};

/** @brief Highest RF_SecFlags value of the Proteus-IV ("ble secflags"). */
#define DEBUG_BLE_SECFLAGS_MAX 9u

/** @brief Default current limit of "load" in mA if none is given. */
#define DEBUG_LOAD_DEFAULT_MA 1000u
/** @brief Highest current limit "load" accepts in mA. */
#define DEBUG_LOAD_MAX_MA 6000u

/** @brief Default duration of "trace" in ms. */
#define DEBUG_TRACE_DEFAULT_MS 10u
/** @brief Longest duration of "trace" in ms. */
#define DEBUG_TRACE_MAX_MS 1000u
/** @brief Longest sample interval of "trace" in us (0 = as fast as possible). */
#define DEBUG_TRACE_MAX_US 10000u

/** @brief Parsed command. */
typedef struct {
    debug_cmd_kind kind; /**< What to do. */
    int channel;         /**< Zero-based channel 0..3, or -1 for "off"/"all". */
    uint32_t value;      /**< ch/pwm/load: percent 0..100; mon: period in ms; log: 0/1; ble: DEBUG_BLE_*; trace: duration in ms. */
    char text[11];       /**< name: channel name (0-terminated, "" = delete). */
    uint32_t limit;      /**< load/unlock: current limit in mA (100..DEBUG_LOAD_MAX_MA, unlock without limit: 0); trace: sample interval in us (0 = fastest); ble secflags: value; ble pin: PIN as number; otherwise 0. */
} debug_cmd;

/** @brief Longest channel name of "name". */
#define DEBUG_NAME_MAX 10u

/** @brief Longest accepted command line without terminator. */
#define DEBUG_CMD_MAX_LINE 48u

/**
 * @brief Parses one command line.
 * @param line NUL-terminated text without line end (may be NULL: EMPTY).
 * @param out  Receives the result; kind is always set.
 * @return true for an executable command (not EMPTY, UNKNOWN or BAD_ARGS).
 */
bool debug_cmd_parse(const char *line, debug_cmd *out);

/** @brief Number of remembered command lines (arrow up/down). */
#define DEBUG_LINE_HISTORY 8u
/** @brief Largest echo produced by one call of debug_line_feed() (redraw of a full line). */
#define DEBUG_LINE_ECHO_MAX (DEBUG_CMD_MAX_LINE+8u)

/** @brief Line editor state: input line, escape sequence parser and history. Zero-initialise. */
typedef struct {
    char line[DEBUG_CMD_MAX_LINE+1u];                        /**< Current input (NUL-terminated). */
    unsigned len;                                            /**< Characters in line. */
    bool overflow;                                           /**< Line got longer than DEBUG_CMD_MAX_LINE. */
    unsigned char esc;                                       /**< 0 none, 1 after ESC, 2 inside ESC [ / ESC O. */
    char history[DEBUG_LINE_HISTORY][DEBUG_CMD_MAX_LINE+1u]; /**< Ring of executed lines. */
    unsigned count;                                          /**< Valid history entries. */
    unsigned newest;                                         /**< Index of the newest entry. */
    int browse;                                              /**< -1 = editing, k = k-th newest entry shown. */
} debug_line;

/** @brief Result of debug_line_feed(). */
typedef enum {
    DEBUG_LINE_NONE,     /**< Nothing to execute yet. */
    DEBUG_LINE_READY,    /**< Complete line in @p cmd (may be empty). */
    DEBUG_LINE_TOO_LONG  /**< Line was longer than DEBUG_CMD_MAX_LINE; discarded. */
} debug_line_event;

/**
 * @brief Feeds one received character into the line editor.
 *
 * Printable characters are echoed, Backspace/DEL removes one, CR or LF ends the line
 * (LF right after CR is ignored). ANSI arrow up/down (ESC [ A/B or ESC O A/B) browse the
 * history; the line is then redrawn with CR + ESC [ K. Other escape sequences are ignored.
 * Non-empty lines are added to the history unless they repeat the newest entry.
 * @param l    Editor state.
 * @param ch   Received character.
 * @param cmd  Receives the complete line on DEBUG_LINE_READY (DEBUG_CMD_MAX_LINE+1 bytes).
 * @param echo Receives the text to send back (DEBUG_LINE_ECHO_MAX bytes, not terminated).
 * @param echo_len Receives the number of echo bytes.
 * @return What happened.
 */
debug_line_event debug_line_feed(debug_line *l, char ch, char *cmd, char *echo, unsigned *echo_len);
#endif
