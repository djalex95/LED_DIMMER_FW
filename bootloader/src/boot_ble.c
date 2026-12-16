/**
 * @file boot_ble.c
 * @brief BLE app protocol in the bootloader (see boot_ble.h).
 */
#include "boot_ble.h"
#include <string.h>

/** @brief Writes a little-endian 32-bit value. */
static void put32(uint8_t *p, uint32_t v) { for (unsigned i = 0; i < 4u; i++) p[i] = (uint8_t)(v >> (8u * i)); }

/** @brief Response header: op | 0x80, seq, status; returns 3. */
static size_t header(uint8_t *out, uint8_t op, uint8_t seq, uint8_t status)
{
    out[0] = (uint8_t)(op | 0x80u);
    out[1] = seq;
    out[2] = status;
    return 3;
}

size_t boot_ble_handle(boot_proto *p, uint32_t serial, const uint8_t *msg, size_t n, uint8_t *out, size_t max, uint32_t now)
{
    if (n < 2u || max < 3u) return 0;
    uint8_t op = msg[0], seq = msg[1];
    const uint8_t *args = msg + 2;
    size_t len = n - 2u;
    if (op & 0x80u) return 0; /* not a request */
    if (op == 0x01u) {        /* GET_INFO */
        if (len) return header(out, op, seq, BOOT_BLE_BAD_LENGTH);
        if (max < 3u + 16u) return header(out, op, seq, BOOT_BLE_TOO_LONG);
        header(out, op, seq, BOOT_BLE_OK);
        out[3] = 1; /* protocol version */
        put32(out + 4, p->image_valid ? p->image.version : 0u);
        put32(out + 8, BOOT_VERSION);
        put32(out + 12, serial);
        out[16] = 0; /* no channels in the bootloader */
        out[17] = (uint8_t)(BOOT_BLE_CAP_UPDATE | BOOT_BLE_CAP_BOOTLOADER | (1u<<6));
        out[18] = 0;
        return 19;
    }
    if (op != BOOT_BLE_OP_UPDATE) return header(out, op, seq, BOOT_BLE_NOT_SUPPORTED);
    if (len < 8u || len > N2K_MAX_DATA) return header(out, op, seq, BOOT_BLE_BAD_LENGTH);
    n2k_message in, reply;
    memset(&in, 0, sizeof in);
    in.pgn = len == 8u ? BOOT_PGN_CONTROL : BOOT_PGN_DATA;
    in.src = BOOT_BLE_SOURCE;
    in.dst = 0;
    in.priority = 6;
    in.len = (uint16_t)len;
    memcpy(in.data, args, len);
    if (!boot_proto_handle(p, &in, &reply, now)) return header(out, op, seq, BOOT_BLE_INVALID);
    if (3u + reply.len > max) return header(out, op, seq, BOOT_BLE_TOO_LONG);
    header(out, op, seq, BOOT_BLE_OK);
    memcpy(out + 3, reply.data, reply.len);
    return 3u + reply.len;
}
