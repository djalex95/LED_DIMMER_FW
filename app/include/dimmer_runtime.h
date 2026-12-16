/**
 * @file dimmer_runtime.h
 * @brief FreeRTOS runtime: owns the dimmer state machine, the outputs and storage.
 *
 * The control task is the only owner of the ::dimmer instance. Other tasks
 * (CAN, BLE, debug console) talk to it through their own command and reply queue.
 * Entry point from main(): dimmer_runtime_start().
 */
#ifndef DIMMER_RUNTIME_H
#define DIMMER_RUNTIME_H
#include "dimmer.h"
#include "output_config.h"

/** @brief Kind of a queued command. */
typedef enum {
    DIMMER_CMD_SET,         /**< dimmer_set(): on/off and brightness. */
    DIMMER_CMD_RESET_FAULT, /**< dimmer_reset_fault(). */
    DIMMER_CMD_CONFIGURE,   /**< dimmer_configure(): low-light level. */
    DIMMER_CMD_OUTPUT,      /**< Output configuration: enabled (field on), trip current, curve (field linear), on/off (field on_off); persisted (key 3). */
    DIMMER_CMD_PWM,         /**< PWM frequency of all channels (field pwm_hz); not stored, 1 kHz after a start. */
    DIMMER_CMD_START,       /**< Start option of all channels (field start_off); persisted (key 3). */
    DIMMER_CMD_NAME         /**< Channel name (fields name, name_length); persisted (key 3). */
} dimmer_command_kind;

/** @brief Command sent to the control task. */
typedef struct {
    dimmer_command_kind kind; /**< What to do. */
    uint32_t request_id;      /**< Echoed in the reply. */
    unsigned channel;         /**< Zero-based channel. */
    bool on;                  /**< SET: requested state. */
    uint16_t brightness;      /**< SET: level in 0.01 % (0 only with on=false, keeps LAST). */
    uint16_t low_light;       /**< CONFIGURE: low-light level in 0.01 %. */
    bool start_off;           /**< START: all channels stay off after a start (else restore with LAST). */
    uint16_t trip_ma;         /**< OUTPUT: channel trip current in mA (OUTPUT_TRIP_MIN_MA..MAX, 100-mA steps). */
    bool linear;              /**< OUTPUT: linear dimming curve instead of CIE 1931. */
    bool on_off;              /**< OUTPUT: channel only switches (ON = 100 %, no dimming). */
    uint16_t pwm_hz;          /**< PWM: frequency in Hz (PWM_HZ_MIN..PWM_HZ_MAX). */
    uint8_t name_length;      /**< NAME: bytes in name (0..OUTPUT_NAME_MAX, 0 = no name). */
    char name[OUTPUT_NAME_MAX]; /**< NAME: channel name (output_config_name_valid()), not 0-terminated. */
} dimmer_command;

/** A queued ON/reset must belong to the same fault state as at submission. */
static inline bool dimmer_command_stale(const dimmer *d,const dimmer_command *c,uint32_t epoch) {
    return c->channel<DIMMER_CHANNELS && (c->kind==DIMMER_CMD_RESET_FAULT ||
           (c->kind==DIMMER_CMD_SET && c->on)) && epoch!=d->fault_epoch[c->channel];
}

/** @brief Result of an executed command. */
typedef struct {
    uint32_t request_id;  /**< From the command. */
    unsigned channel;     /**< From the command. */
    dimmer_result result; /**< Execution result. */
} dimmer_reply;

/**
 * @brief Starts the runtime (queues, control task, storage, CAN) and the scheduler.
 *
 * Called from main() after mx_system_init(); does not return on success.
 */
void dimmer_runtime_start(void);

/** @brief Sender of commands; each client has its own command and reply queue. */
typedef enum {
    DIMMER_CLIENT_CAN,   /**< CAN task (NMEA 2000), 16 entries. */
    DIMMER_CLIENT_BLE,   /**< BLE task (app protocol), 8 entries. */
    DIMMER_CLIENT_DEBUG, /**< Debug console, 4 entries (only used in debug builds). */
    DIMMER_CLIENTS       /**< Number of clients. */
} dimmer_client;

/**
 * @brief Queues a command of @p client for the control task.
 *
 * Task context only. Exactly one task per client consumes its reply stream.
 * True means QUEUED, never APPLIED. No blocking.
 * @param client  Sender.
 * @param command Command to queue (copied).
 * @return true if queued.
 */
bool dimmer_runtime_submit_from(dimmer_client client, const dimmer_command *command);

/**
 * @brief Fetches the next reply for @p client without blocking.
 * @param client Receiver.
 * @param out    Receives the reply.
 * @return true if a reply was available.
 */
bool dimmer_runtime_reply_to(dimmer_client client, dimmer_reply *out);

/** @brief CAN client: dimmer_runtime_submit_from(DIMMER_CLIENT_CAN, ...). */
bool dimmer_runtime_submit(const dimmer_command *);

/** @brief CAN client: dimmer_runtime_reply_to(DIMMER_CLIENT_CAN, ...). */
bool dimmer_runtime_reply(dimmer_reply *);

/**
 * @brief Reports a fault of a channel to the control task.
 *
 * Task context only, separate from the command queue so queue-full cannot hide a trip.
 * @param channel Zero-based channel.
 * @param faults  DIMMER_FAULT_* bits.
 */
void dimmer_runtime_trip(unsigned channel, uint32_t faults);

#if defined(DIMMER_DEBUG_UART) && DIMMER_DEBUG_UART
/** @brief Debug console only: dimmer_runtime_submit_from(DIMMER_CLIENT_DEBUG, ...). */
bool dimmer_runtime_debug_submit(const dimmer_command *);

/** @brief Debug console only: dimmer_runtime_reply_to(DIMMER_CLIENT_DEBUG, ...). */
bool dimmer_runtime_debug_reply(dimmer_reply *);

#endif

/**
 * @brief Channels whose output stage is released (bit i = channel i).
 *
 * Same as output_stage_released(): with the bring-up guard (DIMMER_BRINGUP_LOCK) only
 * released channels can really be switched on, all others answer ON with DIMMER_NOT_READY.
 * @return Bit mask.
 */
uint32_t dimmer_runtime_released(void);

/**
 * @brief Stored output configuration (trip currents, enabled mask).
 *
 * The values the control task loaded at start or got with DIMMER_CMD_OUTPUT. A debug
 * "unlock <n> <mA>" changes only the active trip current (output_stage_trip()), not this.
 * @param out Receives the configuration.
 */
void dimmer_runtime_output_config(output_config *out);

/**
 * @brief Copies a consistent snapshot of all channel states.
 * @param out Receives DIMMER_CHANNELS states.
 */
void dimmer_runtime_get_state(dimmer_channel out[DIMMER_CHANNELS]);
#endif
