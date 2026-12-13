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
    int16_t sec_flags;       /**< RF_SecFlags of the module, -1 = not read. */
    int16_t bonds;           /**< Bonded devices stored in the module, -1 = not read. */
    uint32_t security_events;/**< CMD_SECURITY_IND seen (pairing/encryption results). */
    uint8_t security_status, /**< Status of the last CMD_SECURITY_IND (0 = success). */
            security_level;  /**< Security level of the last successful CMD_SECURITY_IND (1..4). */
    uint32_t passkey_events; /**< CMD_PASSKEY_IND / CMD_DISPLAY_PASSKEY_IND seen (the firmware answers neither). */
    int16_t unbond_result;   /**< Status of the last "delete bonds" (0 = OK), -1 = none yet. */
    int16_t secflags_result; /**< Status of the last "set SecFlags" (0 = OK, -2 = no answer), -1 = none yet. */
    int16_t pin_result;      /**< Status of the last "set static passkey" (0 = OK, -2 = no answer), -1 = none yet. */
    int16_t factory_result;  /**< Factory reset over BLE: -1 none, 0 queued (device restarts), -2 refused. */
    bool pin_default;        /**< Configured PIN is the factory PIN. */
    uint8_t security_store;  /**< ::store_result of the last security record write, 0xFF = none yet. */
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

/** @brief Asks the task to delete all bonds stored in the module (done once no link is open). */
void ble_runtime_unbond(void);

/**
 * @brief Sets RF_SecFlags: stored in the settings (key 4) and written to the module once no link is open
 *        (the module restarts). Values above 9 are ignored.
 * @param flags 0 = no security (development), 5 = static passkey (factory), see the Proteus-IV manual.
 */
void ble_runtime_set_secflags(uint8_t flags);

/**
 * @brief Sets a new pairing PIN: stored, written to the module once no link is open, all bonds deleted.
 * @param pin 6 ASCII digits, NUL-terminated.
 * @return false if invalid or a previous request is still pending.
 */
bool ble_runtime_set_pin(const char *pin);
#endif
