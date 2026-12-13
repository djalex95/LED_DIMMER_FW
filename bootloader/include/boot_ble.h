/**
 * @file boot_ble.h
 * @brief BLE app protocol in the bootloader: GET_INFO and the update tunnel (op 0x30).
 *
 * Pure C (no HAL): the caller (boot_main.c) receives one app protocol message per
 * Proteus DATA_IND and sends the returned response with DATA_REQ. Message format and
 * status codes as in docs/BLE_APP_PROTOCOL.md (op, seq, args -> op|0x80, seq, status, data).
 */
#ifndef BOOT_BLE_H
#define BOOT_BLE_H
#include "boot_proto.h"

/** @brief Response status codes (same values as ble_status in the application). */
enum {
    BOOT_BLE_OK=0,
    BOOT_BLE_INVALID=1,
    BOOT_BLE_UNKNOWN_OP=5,
    BOOT_BLE_BAD_LENGTH=6,
    BOOT_BLE_NOT_SUPPORTED=8,
    BOOT_BLE_TOO_LONG=12
};
/** @brief GET_INFO capability bits in the bootloader: UPDATE and BOOTLOADER (running in the bootloader). */
#define BOOT_BLE_CAP_UPDATE     (1u<<3)
#define BOOT_BLE_CAP_BOOTLOADER (1u<<5)

/**
 * @brief Handles one app protocol message received over BLE.
 *
 * - GET_INFO (0x01): protocol 1, app version (0 without valid image), bootloader version,
 *   serial number, 0 channels, capabilities UPDATE | BOOTLOADER.
 * - UPDATE (0x30): the arguments are one schema 2 request (8 bytes = control message,
 *   longer = data message); boot_proto handles it as sender BOOT_BLE_SOURCE and the reply
 *   bytes follow the status. A request boot_proto ignores gets status INVALID.
 * - Any other operation: NOT_SUPPORTED (the dimmer functions run in the application only).
 * @param p      Update protocol state.
 * @param serial Serial number (device_id.h).
 * @param msg    Received message (op, seq, args).
 * @param n      Message length.
 * @param out    Response buffer.
 * @param max    Usable response length (negotiated BLE payload).
 * @param now_ms Current time in ms.
 * @return Response length, 0 if nothing is sent (message shorter than 2 bytes).
 */
size_t boot_ble_handle(boot_proto *p, uint32_t serial, const uint8_t *msg, size_t n, uint8_t *out, size_t max, uint32_t now_ms);
#endif
