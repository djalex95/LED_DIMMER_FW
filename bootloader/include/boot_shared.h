/**
 * @file boot_shared.h
 * @brief Constants shared by bootloader, application and updater (PGNs, operations, results, modes, handover).
 */
#ifndef BOOT_SHARED_H
#define BOOT_SHARED_H
/* Contract shared by bootloader, application and the PC/Cerbo updater.
 * Byte layouts: docs/CAN_UPDATE_PROTOCOL.md. All integers little endian. */
#include <stdint.h>

/* Fixed bootloader identification block in the last 32 bytes of the boot area. */
/* Product is covered by the manifest CRC. Rev 0.5 only accepts 0x44494D31. */
#define BOOT_PRODUCT        0x4C440061u
#define BOOT_HW_FLAGS       0x04u /* schema 2 INFO byte 7, bits 7:2 */
#define BOOT_MIN_REV061     0x00010300u
#define BOOT_INFO_ADDR      0x0800FFE0u
#define BOOT_INFO_MAGIC     0x54424C44u /* "LDBT" */

/* Handover through TAMP backup registers (survive a system reset, not a power loss
 * without VBAT). BKP0R = magic, BKP1R = ~magic. The bootloader clears both at once. */
#define BOOT_REQUEST_UPDATE 0x5055444Cu /* "LDUP": app asks for update mode */
#define BOOT_REQUEST_ECC    0x4343454Cu /* "LECC": flash ECC double error, never trust the image */

/* NMEA 2000 proprietary update protocol, schema 2 (schema 1 = channel config). */
#define BOOT_PGN_CONTROL    61184u  /* addressed Proprietary A, single frame, 8 bytes */
#define BOOT_PGN_DATA       126720u /* addressed Proprietary fast packet */
#define BOOT_SCHEMA         2u
#define BOOT_REPLY          0x80u

/** @brief Operation code (byte 3 of a request; replies set BOOT_REPLY). */
typedef enum {
    BOOT_OP_INFO   = 1, /* 61184, reply 126720 (26 bytes) */
    BOOT_OP_ENTER  = 2, /* 61184, bytes 5..7 = 'U','P','D' */
    BOOT_OP_BEGIN  = 3, /* 126720: session, 0xFF, 48-byte image header */
    BOOT_OP_DATA   = 4, /* 126720: session, length, offset u32, crc32 u32, data */
    BOOT_OP_FINISH = 5, /* 61184 */
    BOOT_OP_ABORT  = 6, /* 61184 */
    BOOT_OP_BOOT   = 7  /* 61184, bytes 5..7 = 'R','U','N' */
} boot_op;

/** @brief Result code in replies (byte 5). */
typedef enum {
    BOOT_RES_OK = 0,
    BOOT_RES_INVALID = 1,       /* malformed request or rejected image header */
    BOOT_RES_BUSY = 2,          /* another sender owns the session */
    BOOT_RES_SEQUENCE = 3,      /* unexpected offset; reply carries the next expected offset */
    BOOT_RES_CRC = 4,           /* block or image CRC mismatch */
    BOOT_RES_IO = 5,            /* flash erase/program/readback failed, session ended */
    BOOT_RES_NOT_ACTIVE = 6,    /* no session or wrong session id */
    BOOT_RES_NOT_SUPPORTED = 7, /* e.g. BEGIN sent to the application */
    BOOT_RES_NO_IMAGE = 8       /* BOOT requested without a valid image */
} boot_res;

/** @brief Mode reported by INFO and control replies. */
typedef enum {
    BOOT_MODE_APP = 0,       /* application answers */
    BOOT_MODE_WAIT = 1,      /* bootloader, no valid image: waits forever */
    BOOT_MODE_STANDBY = 2,   /* bootloader with valid image: boots after idle timeout */
    BOOT_MODE_UPDATE = 3,    /* session active */
    BOOT_MODE_DONE = 4       /* image committed, waiting for BOOT or timeout */
} boot_mode;

/* BLE transport (docs/BLE_APP_PROTOCOL.md, op UPDATE): the schema 2 messages above travel
 * unchanged in the arguments of app protocol op 0x30; the reply comes back as op 0xB0, seq,
 * status 0, reply bytes. The bootloader treats the BLE client as source address
 * BOOT_BLE_SOURCE (not a valid NMEA 2000 source, so it never collides with a CAN sender). */
#define BOOT_BLE_OP_UPDATE  0x30u
#define BOOT_BLE_SOURCE     0xFDu

/** @brief A session without request from its owner is dropped after this time. */
#define BOOT_SESSION_TIMEOUT_MS 10000u
/** @brief With a valid image the bootloader starts it after this time without schema-2 request. */
#define BOOT_IDLE_TIMEOUT_MS    30000u

#endif
