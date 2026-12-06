/**
 * @file boot_flash.h
 * @brief Flash adapter (::boot_io) of the bootloader on top of HAL2 FLASH.
 *
 * Access is limited to the manifest page and the application slot
 * (BOOT_META_BASE..BOOT_FLASH_END); the bootloader area is never touched.
 */
#ifndef BOOT_FLASH_H
#define BOOT_FLASH_H
#include "boot_image.h"
/* Read-only access, usable before any HAL/clock initialisation. */
/**
 * @brief Fills @p io with read access only (erase/program NULL).
 *
 * Read-only access, usable before any HAL/clock initialisation.
 * @param io Receives the adapter.
 */
void boot_flash_read_only(boot_io *);
/* Full access via HAL2 FLASH. Requires HAL_Init and a running HAL tick. */
/**
 * @brief Initialises HAL2 FLASH and fills @p io with read, erase and program.
 *
 * Full access via HAL2 FLASH. Requires HAL_Init and a running HAL tick.
 * @param io Receives the adapter.
 * @return false if HAL_FLASH_Init failed.
 */
bool boot_flash_init(boot_io *);
#endif
