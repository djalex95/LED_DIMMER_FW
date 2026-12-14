/**
 * @file can_runtime.h
 * @brief FreeRTOS task that runs FDCAN1, the NMEA 2000 node and the CAN bridge.
 */
#ifndef CAN_RUNTIME_H
#define CAN_RUNTIME_H
#include <stdbool.h>
#include <stdint.h>
#include "can_bridge.h"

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
 * @brief Controller error state from FDCAN ECR/PSR.
 * @param tec Transmit error counter (0..255; stays at 128 when no other node acknowledges).
 * @param rec Receive error counter (0..127; 128 when receive error passive).
 * @return 0 error active, 1 error passive, 2 bus-off.
 */
uint8_t can_runtime_bus_state(uint8_t *tec,uint8_t *rec);

/**
 * @brief Reports whether the node is connected to a working NMEA 2000 bus (heartbeat LED).
 *
 * Connected = own address claimed, no CAN error (can_runtime_error()) and the
 * controller is error-active. Without another node nobody acknowledges our frames,
 * TEC rises to 128 and the controller turns error-passive, so a lone node or an
 * unplugged cable reads as not connected.
 * @return true while connected.
 */
bool can_runtime_connected(void);

/**
 * @brief NMEA 2000 source address of the node.
 * @return Claimed address 0..251, or 254 while no address is claimed.
 */
uint8_t can_runtime_address(void);

/**
 * @brief Device name (NMEA 2000 installation description 1), shared with BLE.
 *
 * Factory value "LED-Dimmer-<SN>" (device_id.h); stored descriptions that are
 * empty or still the old factory text "LED Dimmer" are replaced by it.
 * @param out Receives at most DEVICE_NAME_MAX characters and the terminator
 *            (a longer description set over NMEA 2000 is cut).
 * @return false until the CAN task has loaded the stored settings.
 */
bool can_runtime_name(char out[25]);

/** @brief Result of a configuration request to the CAN task. */
typedef enum {
    CAN_CONFIG_OK,        /**< Applied; stored 10 s later with the other NMEA 2000 settings. */
    CAN_CONFIG_INVALID,   /**< Rejected by the NMEA 2000 node (value out of range). */
    CAN_CONFIG_NOT_READY, /**< CAN task not running (yet) or did not answer within 100 ms. */
    CAN_CONFIG_BUSY       /**< A previous request is still being processed. */
} can_config_result;

/** @brief NMEA 2000 node information, published by the CAN task. */
typedef struct {
    uint8_t address;         /**< Claimed source address, 254 = none. */
    uint8_t preferred;       /**< Configured (stored) address. */
    uint8_t device_instance; /**< NAME device instance. */
    uint8_t system_instance; /**< NAME system instance (0..15). */
    uint8_t state;           /**< 0 claim pending, 1 claim wait, 2 ready, 3 cannot claim, 4 duplicate NAME. */
    uint64_t name;           /**< 64-bit NAME. */
    uint16_t manufacturer;   /**< Manufacturer code. */
    uint32_t unique_number;  /**< NAME unique number (21 bit). */
} can_n2k_info;

/**
 * @brief Copies the published node information.
 * @return false until the node runs.
 */
bool can_runtime_n2k_info(can_n2k_info *out);

/**
 * @brief Sets the device name (installation description 1); BLE follows when no link is open.
 *
 * Task context, one caller task (BLE). Waits up to 100 ms for the CAN task.
 * @param name   Characters (not terminated), validated by the caller (device_name_valid()).
 * @param length 1..DEVICE_NAME_MAX.
 */
can_config_result can_runtime_set_name(const char *name, unsigned length);

/**
 * @brief Sets preferred address and instances; a changed address restarts the address claim.
 *
 * Task context, one caller task (BLE). Waits up to 100 ms for the CAN task.
 */
can_config_result can_runtime_set_n2k(uint8_t address, uint8_t device_instance, uint8_t system_instance);

/**
 * @brief Firmware identity for the update protocol (schema 2): bootloader present (image in
 *        the boot slot behind a bootloader with info block), versions, image length.
 *        Reads flash only; any task.
 */
can_boot_info can_runtime_boot_info(void);

/**
 * @brief Hands over to the bootloader (update mode): TAMP request "LDUP", CAN standby, reset.
 *
 * Outputs follow the reset state; the bootloader drives all gates LOW first. Used after
 * an accepted ENTER (CAN or BLE) once its reply has left. Does not return.
 */
__attribute__((noreturn)) void can_runtime_enter_bootloader(void);
#endif
