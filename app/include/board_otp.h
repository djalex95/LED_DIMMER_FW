/* Campertronic C5 identity v1. Read-only, little endian, see docs/OTP.md. */
#ifndef BOARD_OTP_H
#define BOARD_OTP_H
#include <stdint.h>
#include "dimmer_version.h"
#define OTP_DIMMER_REV BOARD_REVISION
#define OTP_NONE UINT32_MAX

static inline uint32_t identity_crc(const uint32_t *words, unsigned count)
{
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        crc ^= words[i];
        for (unsigned bit = 0; bit < 32; ++bit)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
    }
    return ~crc;
}

/* Return zero for unprovisioned boards and UINT32_MAX for any conflict. */
static inline uint32_t identity_read(const volatile uint32_t *otp,
                                     const volatile uint32_t *uid, uint32_t *pin)
{
    uint32_t id[3] = {uid[0], uid[1], uid[2]};
    uint32_t rev = 0;
    unsigned next = 0;
    *pin = OTP_NONE;
    for (unsigned slot = 0; slot < 8; ++slot) {
        uint32_t row[8], blank = UINT32_MAX;
        for (unsigned i = 0; i < 8; ++i) {
            row[i] = otp[8 * slot + i];
            blank &= row[i];
        }
        if (blank == UINT32_MAX) continue;
        if (slot != next++ || row[0] != 0x31505443u ||
            row[1] != ((2001u << 16) | (slot << 8) | 1u) ||
            !row[2] || row[2] > 0xffffffu || row[3] > 36524u ||
            (row[4] != OTP_NONE && row[4] > 999999u) ||
            row[5] != identity_crc(id, 3) || row[6] != 0 ||
            row[7] != identity_crc(row, 7)) return OTP_NONE;
        rev = row[2];
        *pin = row[4];
    }
    return rev;
}
/* C552 OTP has 16-bit ECC. Only erased halfwords with erased ECC data
 * may report a double error. Never suppress errors from program flash. */
static inline int otp_erased_fault(uint32_t status, uint32_t data, uint16_t value)
{
    return (status & FLASH_ECCDETR_OTP_ECC) &&
           (data & FLASH_ECCDR_DATA_ECC) == 0xffffu && value == 0xffffu;
}

#ifndef BOARD_OTP_HOST_TEST
/* Only called during early startup, before enabling interrupts or the RTOS. */
static inline uint32_t board_identity(uint32_t *pin)
{
    uint32_t buffer[64] = {0};
    const volatile uint16_t *src = (const volatile uint16_t *)FLASH_OTP_BASE;
    *pin = OTP_NONE;
    uint32_t enabled = RCC->APB3ENR & RCC_APB3ENR_SBSEN;
    RCC->APB3ENR |= RCC_APB3ENR_SBSEN;
    (void)RCC->APB3ENR;
    __DSB();
    uint32_t saved = SBS->ECCNMIR;
    SBS->ECCNMIR = saved | SBS_ECCNMIR_ECCNMI_MASK_EN;
    __DSB();
    int ok = (SBS->ECCNMIR & SBS_ECCNMIR_ECCNMI_MASK_EN) != 0 &&
             !(FLASH->ECCDETR & FLASH_ECCDETR_ECCD);
    for (unsigned i = 0; ok && i < 128; ++i) {
        uint16_t value = src[i];
        __DSB();
        uint32_t status = FLASH->ECCDETR;
        if (status & FLASH_ECCDETR_ECCD) {
            ok = otp_erased_fault(status, FLASH->ECCDR, value);
            if (status & FLASH_ECCDETR_OTP_ECC)
                FLASH->ECCDETR = FLASH_ECCDETR_ECCD;
            __DSB();
        }
        buffer[i / 2] |= (uint32_t)value << (16u * (i % 2));
    }
    SBS->ECCNMIR = saved;
    __DSB();
    if (!enabled) RCC->APB3ENR &= ~RCC_APB3ENR_SBSEN;
    if (!ok) return OTP_NONE;
    return identity_read(buffer, (const volatile uint32_t *)UID_BASE, pin);
}
#endif
#endif
