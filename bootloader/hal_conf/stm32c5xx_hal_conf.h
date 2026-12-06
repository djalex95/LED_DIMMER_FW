/**
 * @file stm32c5xx_hal_conf.h (bootloader)
 * @brief HAL configuration wrapper of the bootloader.
 */
/* Bootloader HAL configuration: the Cube-generated application configuration plus
 * the flash erase/program services that only the bootloader may use. Found before
 * generated/hal in the include path, so CubeMX regeneration stays valid. */
#ifndef BOOT_HAL_CONF_WRAPPER_H
#define BOOT_HAL_CONF_WRAPPER_H
#include "../../generated/hal/stm32c5xx_hal_conf.h"

#undef USE_HAL_FLASH_PROGRAM_BY_ADDR
#define USE_HAL_FLASH_PROGRAM_BY_ADDR 1U
#undef USE_HAL_FLASH_ERASE_BY_ADDR
#define USE_HAL_FLASH_ERASE_BY_ADDR 1U
#endif
