/**
 * @file ble_runtime.h
 * @brief FreeRTOS task that runs the Proteus-IV BLE module and the app protocol.
 */
#ifndef BLE_RUNTIME_H
#define BLE_RUNTIME_H
#include <stdbool.h>
#include <stdint.h>

/** @brief State of the module driver. */
typedef enum {
    BLE_MODULE_OFF,       /**< Module held in reset. */
    BLE_MODULE_STARTING,  /**< Reset released, waiting for CMD_STARTUP_IND. */
    BLE_MODULE_CONFIG,    /**< Checking/writing the device name. */
    BLE_MODULE_READY,     /**< Advertising, no link. */
    BLE_MODULE_CONNECTED, /**< Connected, data channel not open yet. */
    BLE_MODULE_LINK_OPEN, /**< Data channel open (notifications enabled). */
    BLE_MODULE_ERROR      /**< No answer after several resets; retried every 10 s. */
} ble_module_state;

/** @brief Snapshot of the driver state and counters (debug console). */
typedef struct {
    ble_module_state state;  /**< Driver state. */
    uint8_t conn_id;         /**< Connection id of the open link. */
    uint16_t max_payload;    /**< Radio payload of the link (bytes). */
    uint32_t starts,         /**< Module starts (STARTUP_IND seen). */
             rx_messages,    /**< App messages received. */
             tx_messages,    /**< App messages sent (responses and events). */
             tx_dropped,     /**< Messages dropped (queue full, DATA_REQ refused). */
             frame_errors,   /**< UART frames with bad checksum or length. */
             uart_errors;    /**< USART1 overrun/framing/noise errors. */
    char name[29];           /**< Name the module advertises. */
} ble_runtime_info;

/**
 * @brief Creates the BLE task. Call once after the dimmer runtime created its queues.
 * @return false if the task could not be created.
 */
bool ble_runtime_start(void);

/**
 * @brief Copies the driver state.
 * @param out Receives the snapshot.
 */
void ble_runtime_get_info(ble_runtime_info *out);

/** @brief Asks the task to restart the module (reset pulse). */
void ble_runtime_restart(void);
#endif
