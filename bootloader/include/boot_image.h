#ifndef BOOT_IMAGE_H
#define BOOT_IMAGE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define BOOT_VERSION 0x00010100u /* 1.1.0: CAN update (schema 2) */
#define BOOT_FLASH_BASE 0x08000000u
#define BOOT_META_BASE 0x08010000u
#define BOOT_APP_BASE 0x08012000u
#define BOOT_FLASH_END 0x08080000u
#define BOOT_PAGE_SIZE 8192u
#define BOOT_APP_CAPACITY (BOOT_FLASH_END-BOOT_APP_BASE)
#define BOOT_PRODUCT 0x44494d31u
#define BOOT_HEADER_SIZE 48u
#define BOOT_COMMIT_OFFSET 48u
#define BOOT_BLOCK_SIZE 128u
/* Exact byte encoding, never persist a C struct. All integers little endian. */
typedef struct { uint32_t version,length,crc; } boot_manifest;
typedef struct {
    void *context;
    bool (*read)(void *,uint32_t,void *,size_t);
    bool (*erase)(void *,uint32_t,size_t);
    bool (*program)(void *,uint32_t,const void *,size_t);
} boot_io;
typedef enum {BOOT_OK,BOOT_INVALID,BOOT_IO_ERROR,BOOT_SEQUENCE,BOOT_CRC_ERROR,BOOT_NOT_ACTIVE} boot_result;
typedef struct {
    boot_io io; boot_manifest manifest;
    uint8_t header[BOOT_HEADER_SIZE]; uint32_t offset;bool active;
} boot_update;
uint32_t boot_crc32(const void *,size_t);
bool boot_manifest_decode(const uint8_t header[BOOT_HEADER_SIZE],boot_manifest *);
bool boot_image_valid(const boot_io *,boot_manifest *);
void boot_update_init(boot_update *,const boot_io *);
boot_result boot_update_begin(boot_update *,const uint8_t header[BOOT_HEADER_SIZE]);
boot_result boot_update_write(boot_update *,uint32_t offset,const uint8_t *,size_t,uint32_t block_crc);
boot_result boot_update_finish(boot_update *);
void boot_update_abort(boot_update *);
#endif
