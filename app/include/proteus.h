/**
 * @file proteus.h
 * @brief Frame codec of the Wuerth Proteus-IV command interface (UART, command mode).
 *
 * Frame: STX (0x02), CMD, LENGTH (u16 little endian), PAYLOAD, CS (XOR over all
 * previous bytes including STX). Bits 7..6 of CMD: 00 request, 01 confirmation,
 * 10 indication, 11 response. Plain C, no hardware access, host testable.
 * Source of the command numbers: Proteus-IV user manual and the Wuerth
 * WirelessConnectivity-SDK (WCON_Drivers/ProteusIV).
 */
#ifndef PROTEUS_H
#define PROTEUS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Start byte of every frame. */
#define PROTEUS_STX 0x02u
/** @brief Largest radio payload of one DATA_REQ/DATA_IND (user data, without header byte). */
#define PROTEUS_MAX_RADIO_PAYLOAD 244u
/** @brief Largest frame payload the decoder accepts (radio payload + connection id + RSSI + reserve). */
#define PROTEUS_MAX_PAYLOAD (PROTEUS_MAX_RADIO_PAYLOAD + 8u)
/** @brief Bytes added around the payload (STX, CMD, LENGTH, CS). */
#define PROTEUS_OVERHEAD 5u
/** @brief Payload length of a radio packet before the module reported a larger one (MTU 23). */
#define PROTEUS_DEFAULT_PAYLOAD 19u

/** @name Commands used by the dimmer
 *  @{ */
#define PROTEUS_CMD_RESET_REQ        0x00u
#define PROTEUS_CMD_GETSTATE_REQ     0x01u
#define PROTEUS_CMD_DATA_REQ         0x04u
#define PROTEUS_CMD_DISCONNECT_REQ   0x07u
#define PROTEUS_CMD_DELETEBONDS_REQ  0x0Eu
#define PROTEUS_CMD_GETBONDS_REQ     0x0Fu
#define PROTEUS_CMD_GET_REQ          0x10u
#define PROTEUS_CMD_SET_REQ          0x11u
#define PROTEUS_CMD_RESET_CNF        0x40u
#define PROTEUS_CMD_GETSTATE_CNF     0x41u
#define PROTEUS_CMD_DATA_CNF         0x44u
#define PROTEUS_CMD_DISCONNECT_CNF   0x47u
#define PROTEUS_CMD_DELETEBONDS_CNF  0x4Eu
#define PROTEUS_CMD_GETBONDS_CNF     0x4Fu
#define PROTEUS_CMD_GET_CNF          0x50u
#define PROTEUS_CMD_SET_CNF          0x51u
#define PROTEUS_CMD_STARTUP_IND      0x81u
#define PROTEUS_CMD_DATA_IND         0x84u
#define PROTEUS_CMD_CONNECT_IND      0x86u
#define PROTEUS_CMD_DISCONNECT_IND   0x87u
#define PROTEUS_CMD_SECURITY_IND     0x88u
#define PROTEUS_CMD_PASSKEY_IND      0x8Du
#define PROTEUS_CMD_MAXPAYLOAD_IND   0x93u
#define PROTEUS_CMD_DISPLAY_PASSKEY_IND 0xA4u
#define PROTEUS_CMD_TXCOMPLETE_RSP   0xC4u
#define PROTEUS_CMD_LINKOPEN_RSP     0xC6u
/** @} */

/** @name User settings (CMD_GET_REQ / CMD_SET_REQ index)
 *  @{ */
#define PROTEUS_SETTING_FWVERSION    0x01u
#define PROTEUS_SETTING_DEVICENAME   0x02u
#define PROTEUS_SETTING_BTMAC        0x04u
#define PROTEUS_SETTING_SECFLAGS     0x0Cu
#define PROTEUS_SETTING_STATICPASSKEY 0x12u
/** @} */
/** @brief Longest device name the module stores (RF_DeviceName). */
#define PROTEUS_DEVICENAME_MAX 28u

/** @brief One decoded frame. */
typedef struct {
    uint8_t cmd;                           /**< Command byte. */
    uint16_t length;                       /**< Payload length. */
    uint8_t payload[PROTEUS_MAX_PAYLOAD];  /**< Payload. */
} proteus_frame;

/** @brief Streaming decoder state. */
typedef struct {
    proteus_frame frame; /**< Frame being assembled / last complete frame. */
    uint16_t pos;        /**< Bytes of the current frame received so far (0 = waiting for STX). */
    uint8_t cs;          /**< Running XOR. */
    uint32_t errors;     /**< Frames dropped (bad checksum, too long). */
} proteus_decoder;

/** @brief Resets the decoder (keeps the error counter). */
void proteus_decoder_reset(proteus_decoder *);

/**
 * @brief Feeds one received byte.
 * @param d Decoder.
 * @param b Byte.
 * @return true if this byte completed a valid frame (then in d->frame until the next call).
 */
bool proteus_decoder_feed(proteus_decoder *, uint8_t b);

/**
 * @brief Encodes a frame.
 * @param cmd     Command byte.
 * @param payload Payload (may be NULL if @p length is 0).
 * @param length  Payload length.
 * @param out     Output buffer.
 * @param size    Size of @p out.
 * @return Number of bytes written, 0 if the frame does not fit.
 */
size_t proteus_encode(uint8_t cmd, const uint8_t *payload, uint16_t length, uint8_t *out, size_t size);
#endif
