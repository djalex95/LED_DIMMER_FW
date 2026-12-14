/**
 * @file can_bridge.h
 * @brief Glue between the NMEA 2000 node and the dimmer runtime.
 *
 * The bridge translates received N2K messages into dimmer commands:
 * - switch bank control (PGN 127502) through can_bridge_output(),
 * - private directed PGN 61184, schema 1 (reset fault, configure, query),
 * - private PGN 126720, schema 1 ops 4..7 (channel configuration, hardware trip current),
 * - update schema 2 (INFO and ENTER only; the transfer itself is bootloader-only).
 *
 * It also publishes the channel state through n2k_observe_output() and the measured
 * load current per channel on PGN 65280 (can_bridge_measure()).
 * The bridge owns no hardware: the owner (can_runtime.c) supplies callbacks.
 * See docs/CAN_INTEGRATION.md and docs/CAN_UPDATE_PROTOCOL.md.
 */
#ifndef CAN_BRIDGE_H
#define CAN_BRIDGE_H
#include "dimmer_runtime.h"
#include "n2k.h"
#include "boot_shared.h"

/**
 * @brief Executes one dimmer command.
 *
 * Owner calls execute synchronously: success means executed, not queued.
 * @param context Owner context (can_bridge::context).
 * @param command Command to execute.
 * @return Result reported by the dimmer state machine.
 */
typedef dimmer_result (*can_execute_fn)(void *,const dimmer_command *);

/**
 * @brief Copies the current state of all channels.
 * @param context Owner context (can_bridge::context).
 * @param out     Receives DIMMER_CHANNELS channel states.
 */
typedef void (*can_state_fn)(void *,dimmer_channel [DIMMER_CHANNELS]);

/**
 * @brief Reads the measurement of one channel for PGN 65280.
 * @param context    Owner context (can_bridge::context).
 * @param channel    Zero-based channel.
 * @param milliamps  Receives the mean load current in mA, 0xFFFF if not available.
 * @param centivolts Receives the supply voltage of the channel in 10 mV, 0xFFFF if not available.
 */
typedef void (*can_measure_fn)(void *,unsigned,uint16_t *,uint16_t *);

/**
 * @brief Reads the output configuration (trip currents, enabled, curve, on/off, hardware trip).
 * @param context Owner context (can_bridge::context).
 * @param out     Receives the configuration.
 */
typedef void (*can_output_config_fn)(void *,output_config *);

/** @brief Flag bits of the channel configuration (schema 1 ops 4/5), identical to BLE GET_CONFIG. */
enum { CAN_CFG_ENABLED=1u<<0, CAN_CFG_LINEAR=1u<<2, CAN_CFG_ON_OFF=1u<<3 }; /* bit 1 (former BOOT_MAX) reserved, 0 */
/** @brief Schema 1 operations on PGN 126720 (CAN_INTEGRATION.md). SET_HW_TRIP is refused (INVALID):
 *  the hardware trip follows the channel trip currents. */
enum { CAN_OP_GET_CONFIG=4u, CAN_OP_SET_CONFIG=5u, CAN_OP_GET_HW_TRIP=6u, CAN_OP_SET_HW_TRIP=7u,
       CAN_OP_GET_NAME=8u, CAN_OP_SET_NAME=9u, CAN_OP_GET_START=10u, CAN_OP_SET_START=11u };

/** @brief Firmware identity for the update protocol (schema 2), filled by the owner at start. */
typedef struct {
    bool boot_present;     /**< Running from the boot slot behind a bootloader with info block. */
    uint32_t boot_version, /**< Bootloader version 0x00MMmmpp (only valid if boot_present). */
             app_version,  /**< Application version from the manifest header. */
             app_length;   /**< Application image length in bytes from the manifest header. */
} can_boot_info;

/** @brief Bridge state. One instance, used only from the CAN task. */
typedef struct {
    n2k_node *node;         /**< N2K node used for replies and publications. */
    void *context;          /**< Passed unchanged to execute and state. */
    can_execute_fn execute; /**< Executes dimmer commands. */
    can_state_fn state;     /**< Reads the dimmer state. */
    can_boot_info boot;     /**< Firmware identity reported by update INFO. */
    bool enter_update;      /**< Set by ENTER: owner resets into the bootloader after the reply. */
    can_measure_fn measure; /**< Reads a channel measurement; NULL: no PGN 65280. */
    uint32_t measure_ms;    /**< Period per channel for PGN 65280 in ms (0: off). */
    uint32_t measure_at;    /**< Time of the last measurement message (internal). */
    uint8_t measure_next;   /**< Next channel to report (internal). */
    bool measure_started;   /**< measure_at is valid (internal). */
    can_output_config_fn output_config; /**< Reads the output configuration; NULL: ops 4..7 ignored, all channels dimmable. */
} can_bridge;

/**
 * @brief Output callback of the N2K node for switch bank control (PGN 127502).
 *
 * duty 0 switches OFF and keeps LAST. A duty that only repeats the rounded
 * current level keeps the finer 0.01 % level instead of overwriting it.
 * @param context The can_bridge instance.
 * @param channel Zero-based channel index.
 * @param on      Requested switch state.
 * @param duty    Requested level in percent (0..100).
 * @return true if the command was executed (or nothing had to change).
 */
bool can_bridge_output(void *,uint8_t,bool,uint8_t);

/**
 * @brief Reports the current state of all channels to the N2K node.
 * On/off channels (output configuration) are announced as not dimmable
 * (n2k_identity::dimmable_mask); a change is reported at once.
 *
 * The node sends binary/load status when a value changed (n2k_observe_output()).
 * A channel with latched faults is reported as Error in 127501 (n2k_observe_fault()).
 * @param bridge Bridge instance.
 */
void can_bridge_publish(can_bridge *);

/**
 * @brief Sends the measurement of the next channel on PGN 65280 when it is due.
 *
 * The channels are reported one after another, evenly spread over can_bridge::measure_ms,
 * so every channel is reported once per period. Nothing is sent before the address is
 * claimed; an unavailable value is sent as 0xFFFF, never as 0.
 * @param bridge Bridge instance.
 * @param now    Current time in ms.
 */
void can_bridge_measure(can_bridge *,uint32_t);

/**
 * @brief Handles a received private message (PGN 61184 / 126720).
 *
 * Private directed PGN 61184, schema 1 (CAN_INTEGRATION.md) and update schema 2
 * (CAN_UPDATE_PROTOCOL.md: INFO and ENTER only, transfer is bootloader-only).
 * Messages for other addresses, other vendors or replies are ignored.
 * @param context The can_bridge instance.
 * @param message Received message.
 */
void can_bridge_message(void *,const n2k_message *);

/**
 * @brief Update schema 2 in the application (INFO and ENTER), shared by CAN and BLE.
 *
 * The caller checked the vendor word (bytes 0..1). Requests are the 8-byte control
 * messages of CAN_UPDATE_PROTOCOL.md; all other operations are NOT_SUPPORTED.
 * @param boot  Firmware identity.
 * @param req   Request bytes (vendor, schema, op, id, ...).
 * @param len   Request length (8 for INFO/ENTER).
 * @param reply Receives the reply (26 bytes for INFO, else 8).
 * @param enter Set to true if ENTER was accepted (reset into the bootloader after the reply).
 * @return Reply length (8 or 26), 0 if @p req is not a schema 2 request.
 */
size_t can_bridge_update(const can_boot_info *boot,const uint8_t *req,size_t len,uint8_t reply[26],bool *enter);
#endif
