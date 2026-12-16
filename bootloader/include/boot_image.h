/**
 * @file boot_image.h
 * @brief Flash layout, image manifest and power-fail safe update of the application slot.
 *
 * Flash layout (512 KiB):
 * | Address     | Size    | Content                                          |
 * |-------------|---------|--------------------------------------------------|
 * | 0x08000000  | 64 KiB  | bootloader (info block in the last 32 bytes)      |
 * | 0x08010000  | 8 KiB   | manifest page: 48-byte header + 16-byte commit    |
 * | 0x08012000  | 440 KiB | application slot                                 |
 *
 * Manifest header (48 bytes, little endian): "LDIM", format 1, product,
 * load address, app version, minimum bootloader version, length, image CRC-32,
 * header CRC-32 over bytes 0..31, 12 zero bytes. The image counts as valid only
 * if header, commit record, vector table and CRC-32 of the payload are correct.
 *
 * Update order: erase manifest page, erase slot, program blocks with readback,
 * check CRC, program header, program commit record last.
 */
#ifndef BOOT_IMAGE_H
#define BOOT_IMAGE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "dimmer_version.h"
/** @brief Bootloader version 0x00MMmmpp, defined in dimmer_version.h (1.1.0: CAN update, schema 2; 1.2.0: update also over BLE; 1.2.2: ERR LED in update mode). */
#define BOOT_VERSION DIMMER_BOOT_VERSION
/* Flash layout, see file header. */
#define BOOT_FLASH_BASE 0x08000000u
#define BOOT_META_BASE 0x08010000u
#define BOOT_APP_BASE 0x08012000u
#define BOOT_FLASH_END 0x08080000u
#define BOOT_PAGE_SIZE 8192u
#define BOOT_APP_CAPACITY (BOOT_FLASH_END-BOOT_APP_BASE)
#include "boot_shared.h"
/** Validate the SWD station's 32-byte board record against the actual MCU. */
bool boot_identity_valid(const uint32_t info[8],const uint32_t uid[3]);
/* Manifest geometry and transfer block size (multiple of the 16-byte flash unit). */
#define BOOT_HEADER_SIZE 48u
#define BOOT_COMMIT_OFFSET 48u
#define BOOT_BLOCK_SIZE 128u
/* Exact byte encoding, never persist a C struct. All integers little endian. */
/** @brief Decoded manifest: app version, payload length, payload CRC-32. */
/** @brief Flash access used by the image logic (real flash or test simulation); return false on error. */
typedef struct { uint32_t version,length,crc; } boot_manifest;
typedef struct {
    void *context;
    bool (*read)(void *,uint32_t,void *,size_t);
    bool (*erase)(void *,uint32_t,size_t);
    bool (*program)(void *,uint32_t,const void *,size_t);
} boot_io;
/** @brief Result of an image operation. */
typedef enum {BOOT_OK,BOOT_INVALID,BOOT_IO_ERROR,BOOT_SEQUENCE,BOOT_CRC_ERROR,BOOT_NOT_ACTIVE} boot_result;
/** @brief Running update: flash access, decoded manifest, raw header and next expected offset. */
typedef struct {
    boot_io io; boot_manifest manifest;
    uint8_t header[BOOT_HEADER_SIZE]; uint32_t offset;bool active;
} boot_update;
/** @brief CRC-32 (IEEE). */
uint32_t boot_crc32(const void *,size_t);
/**
 * @brief Validates a 48-byte manifest header.
 * @param header Header bytes.
 * @param out    Receives version, length and CRC.
 * @return false if any field is invalid (magic, product, address, minimum bootloader version, length, header CRC).
 */
bool boot_manifest_decode(const uint8_t header[BOOT_HEADER_SIZE],boot_manifest *);
/**
 * @brief Checks the committed image in flash (header, commit record, vector table, payload CRC).
 * @param io  Flash access (read only is enough).
 * @param out Receives the manifest, may be NULL.
 * @return true if the application may be started.
 */
bool boot_image_valid(const boot_io *,boot_manifest *);
/** @brief Prepares an update context; no flash access. */
void boot_update_init(boot_update *,const boot_io *);
/**
 * @brief Starts an update: invalidates the old image and erases the slot for the new length.
 * @return BOOT_OK, BOOT_INVALID (header) or BOOT_IO_ERROR.
 */
boot_result boot_update_begin(boot_update *,const uint8_t header[BOOT_HEADER_SIZE]);
/**
 * @brief Programs one block at @p offset (16-byte aligned, max. BOOT_BLOCK_SIZE).
 *
 * Blocks must arrive in order; repeating an already programmed block with identical
 * data returns BOOT_OK (idempotent retry).
 * @return BOOT_OK, BOOT_SEQUENCE, BOOT_CRC_ERROR, BOOT_INVALID, BOOT_NOT_ACTIVE or BOOT_IO_ERROR.
 */
boot_result boot_update_write(boot_update *,uint32_t offset,const uint8_t *,size_t,uint32_t block_crc);
/**
 * @brief Verifies the payload CRC and commits header and commit record.
 * @return BOOT_OK, BOOT_SEQUENCE (incomplete), BOOT_CRC_ERROR, BOOT_NOT_ACTIVE or BOOT_IO_ERROR.
 */
boot_result boot_update_finish(boot_update *);
/** @brief Ends the session; the slot stays invalid until a new update finishes. */
void boot_update_abort(boot_update *);
#endif
