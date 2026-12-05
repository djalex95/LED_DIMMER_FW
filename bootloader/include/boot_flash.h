#ifndef BOOT_FLASH_H
#define BOOT_FLASH_H
#include "boot_image.h"
/* Read-only access, usable before any HAL/clock initialisation. */
void boot_flash_read_only(boot_io *);
/* Full access via HAL2 FLASH. Requires HAL_Init and a running HAL tick. */
bool boot_flash_init(boot_io *);
#endif
