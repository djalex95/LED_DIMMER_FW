/**
 * @file dimmer_runtime.h
 * @brief FreeRTOS runtime: owns the dimmer state machine, the outputs and storage.
 *
 * The control task is the only owner of the ::dimmer instance. Other tasks
 * (CAN, later BLE) talk to it through a command queue and a reply queue.
 * Entry point from main(): dimmer_runtime_start().
 */
#ifndef DIMMER_RUNTIME_H
#define DIMMER_RUNTIME_H
#include "dimmer.h"

/** @brief Kind of a queued command. */
typedef enum {
    DIMMER_CMD_SET,         /**< dimmer_set(): on/off and brightness. */
    DIMMER_CMD_RESET_FAULT, /**< dimmer_reset_fault(). */
    DIMMER_CMD_CONFIGURE    /**< dimmer_configure(): low-light and start option. */
} dimmer_command_kind;

/** @brief Command sent to the control task. */
typedef struct {
    dimmer_command_kind kind; /**< What to do. */
    uint32_t request_id;      /**< Echoed in the reply. */
    unsigned channel;         /**< Zero-based channel. */
    bool on;                  /**< SET: requested state. */
    uint16_t brightness;      /**< SET: level in 0.01 % (0 only with on=false, keeps LAST). */
    uint16_t low_light;       /**< CONFIGURE: low-light level in 0.01 %. */
    bool boot_max;            /**< CONFIGURE: start option MAX. */
} dimmer_command;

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

/**
 * @brief Queues a command for the control task.
 *
 * Task context only. Single future protocol router owns the reply stream.
 * True means QUEUED, never APPLIED. No blocking.
 * @param command Command to queue (copied).
 * @return true if queued.
 */
bool dimmer_runtime_submit(const dimmer_command *);

/**
 * @brief Fetches the next reply without blocking.
 * @param out Receives the reply.
 * @return true if a reply was available.
 */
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
/**
 * @brief Debug console only: queues a command on a separate queue (4 entries).
 *
 * Executed by the control task like a CAN command (same bring-up guard), the reply
 * goes to dimmer_runtime_debug_reply(), never to the CAN reply stream.
 * @param command Command to queue (copied).
 * @return true if queued.
 */
bool dimmer_runtime_debug_submit(const dimmer_command *);

/**
 * @brief Debug console only: fetches the next reply to a debug command without blocking.
 * @param out Receives the reply.
 * @return true if a reply was available.
 */
bool dimmer_runtime_debug_reply(dimmer_reply *);

/**
 * @brief Debug console only ("unlock"): lifts the bring-up guard for channel @p ch until the next reset.
 *
 * ON of this channel is then really applied (BTS IN + DEN/DSEL, TIM8 duty from the level).
 * The caller must supervise the IS reading and report an overcurrent with dimmer_runtime_trip().
 * @param ch Zero-based channel.
 * @return false for an invalid channel.
 */
bool dimmer_runtime_debug_unlock(unsigned ch);

/** @brief Debug console only: bit i set = channel i unlocked. */
uint32_t dimmer_runtime_debug_unlocked(void);
#endif

/**
 * @brief Copies a consistent snapshot of all channel states.
 * @param out Receives DIMMER_CHANNELS states.
 */
void dimmer_runtime_get_state(dimmer_channel out[DIMMER_CHANNELS]);
#endif
