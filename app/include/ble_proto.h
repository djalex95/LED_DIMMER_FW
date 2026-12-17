/**
 * @file ble_proto.h
 * @brief App protocol of the dimmer on the Proteus-IV data channel (see docs/BLE_APP_PROTOCOL.md).
 *
 * One message = one radio packet of the transparent data channel (the module adds and
 * removes the 0x01 header byte of the GATT packets). Little endian.
 * - Request:  op (0x01..0x3F), seq, arguments.
 * - Response: op | 0x80, seq (echoed), status (ble_status), data.
 * - Event:    op 0x40..0x7F, running event counter, data (sent without request).
 *
 * The module is plain C without RTOS or hardware access: the owner (ble_runtime.c)
 * supplies callbacks and calls ble_proto_handle() for each received message and
 * ble_proto_poll_event() periodically while a link is open. Host testable.
 */
#ifndef BLE_PROTO_H
#define BLE_PROTO_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "dimmer_runtime.h"
#include "output_config.h"

/** @brief Protocol version reported by GET_INFO. */
#define BLE_PROTO_VERSION 1u
/** @brief Response flag in the op byte. */
#define BLE_RESPONSE 0x80u
/** @brief Bytes of one channel record (GET_CHANNEL, GET_CHANNELS, SET_CHANNEL, EVT_CHANNEL). */
#define BLE_CHANNEL_RECORD 13u
/** @brief Bytes of the channel configuration record (GET_CONFIG, SET_CONFIG). */
#define BLE_CONFIG_RECORD 6u
/** @brief Bytes of the NMEA 2000 record (GET_N2K). */
#define BLE_N2K_RECORD 19u
/** @brief Flag bits of the channel configuration record. */
enum { BLE_CFG_ENABLED=1u<<0, BLE_CFG_LINEAR=1u<<2, BLE_CFG_ON_OFF=1u<<3 }; /* bit 1 (former BOOT_MAX) reserved, 0 */
/** @brief Bytes of the GET_SECURITY record. */
#define BLE_SECURITY_RECORD 3u
/** @brief Flag bits of the GET_SECURITY record. */
enum { BLE_SEC_DEFAULT_PIN=1u<<0 };
/** @brief Bytes of the device status record (GET_STATUS, EVT_STATUS). */
#define BLE_STATUS_RECORD 12u
/** @brief Value of a current that is not available. */
#define BLE_CURRENT_UNKNOWN 0xFFFFu
/** @brief Shortest and longest interval of periodic channel events (SUBSCRIBE), ms. */
#define BLE_LIVE_MIN_MS 200u
#define BLE_LIVE_MAX_MS 10000u

/** @brief Operations (requests) and events. */
enum {
    BLE_OP_GET_INFO=0x01,     /**< Versions, serial number, capabilities. */
    BLE_OP_GET_STATUS=0x02,   /**< Device status record. */
    BLE_OP_GET_CHANNEL=0x03,  /**< One channel record (arg: channel). */
    BLE_OP_GET_CHANNELS=0x04, /**< All channel records. */
    BLE_OP_SUBSCRIBE=0x05,    /**< Interval of periodic channel events (arg: u16 ms, 0 = off). */
    BLE_OP_SET_CHANNEL=0x10,  /**< Switch/dim one channel (args: channel, on, level u16). */
    BLE_OP_SET_ALL=0x11,      /**< Switch/dim all channels (args: on, level u16). */
    BLE_OP_RESET_FAULT=0x12,  /**< Clear latched faults (arg: channel; channel must be off). */
    BLE_OP_UNLOCK=0x13,       /**< Release the output stage of a channel until reset (bring-up builds). */
    BLE_OP_GET_CONFIG=0x20,   /**< Configuration of one channel (arg: channel). */
    BLE_OP_SET_CONFIG=0x21,   /**< Set configuration (args: channel, flags, low-light u16, trip mA u16). */
    BLE_OP_GET_NAME=0x22,     /**< Device name (BLE and NMEA 2000). */
    BLE_OP_SET_NAME=0x23,     /**< Set device name (args: 1..24 ASCII characters). */
    BLE_OP_GET_N2K=0x24,      /**< NMEA 2000 address, instances, NAME. */
    BLE_OP_SET_N2K=0x25,      /**< Set NMEA 2000 address and instances (args: address, device instance, system instance). */
    BLE_OP_SET_PIN=0x26,      /**< Set pairing PIN (args: 6 ASCII digits); deletes all bonds. */
    BLE_OP_FACTORY_RESET=0x27,/**< Factory reset (args: level 1..3 = A..C, 'R','S','T'); device restarts. */
    BLE_OP_GET_SECURITY=0x28, /**< Security state: secflags, bonds, flags (bit0 = factory PIN). */
    BLE_OP_GET_PWM=0x29,      /**< PWM frequency of all channels (u16 Hz). */
    BLE_OP_SET_PWM=0x2A,      /**< Set PWM frequency (arg: u16 Hz, 200..2000); stored. */
    BLE_OP_GET_HW_TRIP=0x2B,  /**< Hardware trip current of all channels (u16 mA): highest channel trip + 1 A, 2500..9500. */
    BLE_OP_SET_HW_TRIP=0x2C,  /**< No longer supported (NOT_SUPPORTED): the hardware trip follows the channels. */
    BLE_OP_GET_START=0x2D,    /**< Start option of all channels (u8: 0 = last state, 1 = stay off). */
    BLE_OP_SET_START=0x2E,    /**< Set start option (arg: u8 0/1); stored. */
    BLE_OP_TRACE=0x33,
    BLE_OP_GET_CH_NAME=0x31,  /**< Name of one channel (arg: channel; data: channel, 0..10 bytes UTF-8). */
    BLE_OP_SET_CH_NAME=0x32,  /**< Set channel name (args: channel, 0..10 bytes UTF-8, no control characters); stored. */
    BLE_OP_UPDATE=0x30,       /**< Firmware update: one CAN update schema 2 request (CAN_UPDATE_PROTOCOL.md) as arguments, reply bytes as data. */
    BLE_EVT_CHANNEL=0x41,     /**< Channel record changed (or periodic, see SUBSCRIBE). */
    BLE_EVT_STATUS=0x42       /**< Device status changed. */
};

/** @brief Status byte of a response; 0..4 are identical to ::dimmer_result. */
typedef enum {
    BLE_OK=0,               /**< Done. */
    BLE_INVALID=1,          /**< Argument out of range. */
    BLE_LOCKED=2,           /**< Channel has a latched fault; reset it first. */
    BLE_NOT_READY=3,        /**< Output stage not released (bring-up guard) or not ready yet. */
    BLE_IO_ERROR=4,         /**< Hardware rejected the request. */
    BLE_UNKNOWN_OP=5,       /**< Operation not known. */
    BLE_BAD_LENGTH=6,       /**< Wrong message length for this operation. */
    BLE_BUSY=7,             /**< Queue full, try again. */
    BLE_NOT_SUPPORTED=8,    /**< Known but not available in this firmware/build. */
    BLE_AUTH_REQUIRED=9,    /**< Reserved: pairing/PIN required. */
    BLE_STORAGE_ERROR=10,   /**< Reserved: settings could not be stored (stores are asynchronous, see GET_STATUS). */
    BLE_DISABLED=11,        /**< Channel disabled by the configuration (SET_CHANNEL/SET_ALL with on). */
    BLE_TOO_LONG=12         /**< Response does not fit the negotiated payload; request a larger MTU. */
} ble_status;

/** @brief Capability bits of GET_INFO. */
enum {
    BLE_CAP_TRACE=1u<<7,
    BLE_CAP_HW061=1u<<6,
    BLE_CAP_CURRENT=1u<<0,       /**< Load current measurement available. */
    BLE_CAP_BRINGUP_LOCK=1u<<1,  /**< Build with bring-up guard (outputs need UNLOCK). */
    BLE_CAP_CONFIG=1u<<2,        /**< Configuration operations (0x20..) available. */
    BLE_CAP_UPDATE=1u<<3,        /**< Firmware update over BLE available. */
    BLE_CAP_PIN=1u<<4,           /**< Write access needs pairing/PIN. */
    BLE_CAP_BOOTLOADER=1u<<5     /**< Answered by the bootloader (update mode): only GET_INFO and UPDATE. */
};

/** @brief Flag bits of a channel record. */
enum {
    BLE_CH_ON=1u<<0,              /**< Output switched on. */
    /* bit 1 (former BOOT_MAX) reserved, 0 */
    BLE_CH_RESTORE_PENDING=1u<<2, /**< Stored ON state not applied yet after start. */
    BLE_CH_RELEASED=1u<<3,        /**< Output stage released (bring-up guard lifted). */
    BLE_CH_ENABLED=1u<<4,         /**< Channel enabled by configuration. */
    BLE_CH_CURRENT_VALID=1u<<5    /**< current_ma holds a measured value. */
};

/** @brief Flag bits of the device status record. */
enum {
    BLE_ST_STORAGE_ERROR=1u<<0, /**< Settings store not usable (ERR LED). */
    BLE_ST_CAN_ERROR=1u<<1,     /**< CAN error (ERR LED). */
    BLE_ST_N2K_CLAIMED=1u<<2,   /**< NMEA 2000 address claimed. */
    BLE_ST_BRINGUP_LOCK=1u<<3,  /**< Bring-up guard active (build option). */
    BLE_ST_FAULT=1u<<4          /**< At least one channel has a latched fault. */
};

/** @brief Device status as supplied by the owner. */
typedef struct {
    uint16_t flags;       /**< BLE_ST_* bits (BLE_ST_FAULT is added by the module). */
    uint32_t uptime_s;    /**< Seconds since start. */
    uint16_t vin1_mv;     /**< Supply voltage VIN1 in mV, BLE_CURRENT_UNKNOWN if not measured. */
    uint16_t vin2_mv;     /**< Supply voltage VIN2 in mV, BLE_CURRENT_UNKNOWN if not measured. */
    uint8_t storage;      /**< ::store_result of the settings store. */
    uint8_t n2k_address;  /**< NMEA 2000 source address (254 = none). */
} ble_device_status;

/** @brief NMEA 2000 information as supplied by the owner. */
typedef struct {
    uint8_t address;          /**< Claimed source address, 254 = none. */
    uint8_t preferred;        /**< Configured (stored) address. */
    uint8_t device_instance;  /**< NAME device instance (0..255). */
    uint8_t system_instance;  /**< NAME system instance (0..15). */
    uint8_t state;            /**< 0 claim pending, 1 claim wait, 2 ready, 3 cannot claim, 4 duplicate NAME. */
    uint64_t name;            /**< 64-bit NAME. */
    uint16_t manufacturer;    /**< Manufacturer code (11 bit). */
    uint32_t unique_number;   /**< Unique number (21 bit). */
} ble_n2k_info;

/** @brief Callbacks of the owner. */
typedef struct {
    void *context;                                              /**< First argument of each callback. */
    dimmer_result (*execute)(void *, const dimmer_command *, bool *busy); /**< Executes synchronously; *busy = queue full. */
    void (*state)(void *, dimmer_channel [DIMMER_CHANNELS]);    /**< Channel snapshot. */
    uint32_t (*released)(void *);                               /**< Released output stages (bit mask). */
    bool (*current)(void *, unsigned, uint16_t *mean_ma, uint16_t *peak_ma); /**< Load current; false = not available. */
    ble_status (*unlock)(void *, unsigned);                     /**< Releases the output stage of a channel. */
    void (*output_config)(void *, output_config *);           /**< Output configuration (trip currents, enabled, curve, PWM). */
    ble_status (*set_config)(void *, unsigned ch, bool enabled, bool linear, bool on_off, uint16_t low_light, uint16_t trip_ma); /**< Applies and persists a channel configuration (values validated). */
    bool (*get_name)(void *, char out[25]);                    /**< Device name; false if not available yet. */
    ble_status (*set_name)(void *, const char *name, unsigned length); /**< Sets the device name (validated). */
    bool (*get_n2k)(void *, ble_n2k_info *);                    /**< NMEA 2000 information; false if not available. */
    ble_status (*set_n2k)(void *, uint8_t address, uint8_t device_instance, uint8_t system_instance); /**< Validated. */
    void (*status)(void *, ble_device_status *);                /**< Device status. */
    /** UPDATE: handles one schema 2 request; writes the reply to @p reply (max. @p max bytes) and its length to *reply_len. */
    ble_status (*update)(void *, const uint8_t *request, size_t length, uint8_t *reply, size_t max, size_t *reply_len);
    ble_status (*set_pin)(void *, const char pin[6]);           /**< Stores a new PIN (validated); bonds are deleted. */
    /** FACTORY_RESET: schedules the reset of @p level (1..3, validated) after the response has been sent. */
    ble_status (*factory_reset)(void *, uint8_t level);
    /** GET_SECURITY: RF_SecFlags, number of bonds (0xFF unknown), factory PIN active. */
    void (*security)(void *, uint8_t *secflags, uint8_t *bonds, bool *default_pin);
    ble_status (*trace)(const uint8_t *,size_t,uint8_t *,size_t *);
} ble_proto_ops;

/** @brief Fixed device information for GET_INFO. */
typedef struct {
    uint32_t app_version;  /**< 0x00MMmmpp. */
    uint32_t boot_version; /**< 0x00MMmmpp, 0 without bootloader. */
    uint32_t serial;       /**< Serial number (device_id.h). */
    uint16_t capabilities; /**< BLE_CAP_* bits. */
} ble_info;

/** @brief Protocol state of one connection. */
typedef struct {
    ble_proto_ops ops;                                     /**< Owner callbacks. */
    ble_info info;                                         /**< GET_INFO content. */
    uint8_t sent[DIMMER_CHANNELS][BLE_CHANNEL_RECORD];     /**< Last reported record per channel (without current). */
    uint8_t sent_status[BLE_STATUS_RECORD];                /**< Last reported status (without uptime). */
    uint16_t live_ms;                                      /**< Interval of periodic channel events, 0 = off. */
    uint32_t live_at;                                      /**< Start of the current live period. */
    uint8_t live_next;                                     /**< Next channel of the running live round, DIMMER_CHANNELS = idle. */
    uint8_t event_counter;                                 /**< Counter of sent events. */
} ble_proto;

/**
 * @brief Initialises the protocol state.
 * @param p    Instance.
 * @param ops  Owner callbacks (copied).
 * @param info Device information (copied).
 */
void ble_proto_init(ble_proto *, const ble_proto_ops *, const ble_info *);

/**
 * @brief Starts a new connection: live events off, current state becomes the baseline.
 * @param p   Instance.
 * @param now Current time in ms.
 */
void ble_proto_connected(ble_proto *, uint32_t now);

/**
 * @brief Handles one received message.
 * @param p        Instance.
 * @param request  Message.
 * @param length   Message length.
 * @param response Output buffer.
 * @param max      Largest response the link can carry (radio payload).
 * @param now      Current time in ms.
 * @return Length of the response, 0 if the message is ignored (shorter than 2 bytes or not a request).
 */
size_t ble_proto_handle(ble_proto *, const uint8_t *request, size_t length, uint8_t *response, size_t max, uint32_t now);

/**
 * @brief Builds the next pending event (state change, then periodic live events).
 * @param p   Instance.
 * @param out Output buffer.
 * @param max Largest message the link can carry.
 * @param now Current time in ms.
 * @return Length of the event, 0 if none is pending.
 */
size_t ble_proto_poll_event(ble_proto *, uint8_t *out, size_t max, uint32_t now);
#endif
