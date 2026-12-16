#ifndef REV061_MATH_H
#define REV061_MATH_H
#include <stdint.h>

/* Nominal 3.3 V reference, 200 mV/A, LIMIT = 400 mV + 0.488 * DAC. */
static inline uint16_t rev061_current_ma(uint16_t raw)
{
    return (raw * 16500u + 2047u) / 4095u;
}

static inline uint16_t rev061_dac_code(uint16_t ma)
{
    if (ma <= 2000u) return 0;
    uint64_t code = ((uint64_t)(ma-2000u)*4095u*200u + 805200u) / 1610400u;
    return code > 4095u ? 4095u : (uint16_t)code;
}
#endif
