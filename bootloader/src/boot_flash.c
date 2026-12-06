/**
 * @file boot_flash.c
 * @brief Real flash adapter for boot_image.c: ST HAL2 FLASH, polling mode, quad-word programming.
 *
 * Only the manifest page and the application slot are reachable; the boot area and
 * everything above the slot are refused before the HAL is called.
 */
#include "boot_flash.h"
#include "stm32_hal.h"
#include <string.h>

#define BANK_SPLIT (FLASH_BASE + FLASH_BANK_SIZE) /* operations must not cross banks */

/** @brief HAL flash handle, initialised by boot_flash_init(). */
static hal_flash_handle_t flash;

/** @brief True if [address, address+count) lies inside manifest page + application slot. */
static bool in_window(uint32_t address, size_t count)
{
    return address >= BOOT_META_BASE && address <= BOOT_FLASH_END && count <= BOOT_FLASH_END - address;
}

/** @brief boot_io::read: memory-mapped read of the allowed window. */
static bool read_flash(void *ctx, uint32_t address, void *out, size_t count)
{
    (void)ctx;
    if (!in_window(address, count)) return false;
    /* Double ECC errors raise an NMI, handled in boot_main.c by reset into recovery. */
    memcpy(out, (const void *)address, count);
    return true;
}

/** @brief boot_io::erase: erases whole pages, split at the bank boundary. */
static bool erase_flash(void *ctx, uint32_t address, size_t count)
{
    (void)ctx;
    if (!in_window(address, count) || (address % BOOT_PAGE_SIZE) || (count % BOOT_PAGE_SIZE)) return false;
    bool ok = HAL_FLASH_ITF_Unlock(HAL_FLASH) == HAL_OK;
    while (ok && count) {
        uint32_t chunk = (uint32_t)count;
        if (address < BANK_SPLIT && address + chunk > BANK_SPLIT) chunk = BANK_SPLIT - address;
        ok = HAL_FLASH_EraseByAddr(&flash, address, chunk, 10000u) == HAL_OK;
        address += chunk;
        count -= chunk;
    }
    (void)HAL_FLASH_ITF_Lock(HAL_FLASH);
    return ok;
}

/** @brief boot_io::program: programs 16-byte units (max. BOOT_BLOCK_SIZE), split at the bank boundary. */
static bool program_flash(void *ctx, uint32_t address, const void *data, size_t count)
{
    (void)ctx;
    uint32_t words[BOOT_BLOCK_SIZE / 4];
    if (!in_window(address, count) || (address % 16u) || (count % 16u) || count == 0 || count > sizeof words) {
        return false;
    }
    memcpy(words, data, count); /* HAL needs word alignment, the caller's buffer is bytes */
    const uint8_t *bytes = (const uint8_t *)words;
    bool ok = HAL_FLASH_ITF_Unlock(HAL_FLASH) == HAL_OK;
    while (ok && count) {
        uint32_t chunk = (uint32_t)count;
        if (address < BANK_SPLIT && address + chunk > BANK_SPLIT) chunk = BANK_SPLIT - address;
        ok = HAL_FLASH_ProgramByAddr(&flash, address, (const uint32_t *)(const void *)bytes, chunk, 100u) == HAL_OK;
        address += chunk;
        bytes += chunk;
        count -= chunk;
    }
    (void)HAL_FLASH_ITF_Lock(HAL_FLASH);
    return ok;
}

/** @brief Initialises the HAL flash driver and fills @p io with full access. */
bool boot_flash_init(boot_io *io)
{
    /* Default programming mode after init is quad-word (16 bytes), matching boot_image.c. */
    if (HAL_FLASH_Init(&flash, HAL_FLASH) != HAL_OK) return false;
    *io = (boot_io){NULL, read_flash, erase_flash, program_flash};
    return true;
}

/** @brief Fills @p io with read access only (no HAL init, no erase/program). */
void boot_flash_read_only(boot_io *io)
{
    *io = (boot_io){NULL, read_flash, NULL, NULL};
}
