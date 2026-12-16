#include <assert.h>
#include <string.h>
#define BOARD_OTP_HOST_TEST
#define FLASH_ECCDETR_OTP_ECC (1u << 24)
#define FLASH_ECCDR_DATA_ECC 0xffffu
#define UID_BASE 0x08fff800u
#include "board_otp.h"

int main(void)
{
    assert(otp_erased_fault(1u << 24, 0xffff, 0xffff));
    assert(!otp_erased_fault(0, 0xffff, 0xffff));
    assert(!otp_erased_fault(1u << 24, 0xfffe, 0xffff));
    assert(!otp_erased_fault(1u << 24, 0xffff, 0xfffe));
    uint32_t uid[] = {0x03020100, 0x07060504, 0x0b0a0908};
    uint32_t otp[64], pin;
    memset(otp, 0xff, sizeof otp);
    assert(identity_read(otp, uid, &pin) == 0 && pin == OTP_NONE);
    assert(identity_crc(uid, 3) == 0x9270c965u);
    uint32_t row[] = {0x31505443, 0x07d10001, 0x500, 0, 123, 0x9270c965, 0, 0};
    row[7] = identity_crc(row, 7);
    memcpy(otp, row, sizeof row);
    assert(identity_read(otp, uid, &pin) == 0x500 && pin == 123);
    row[1] += 256;
    row[2] = 0x601;
    row[7] = identity_crc(row, 7);
    memcpy(otp+8, row, sizeof row);
    assert(identity_read(otp, uid, &pin) == 0x601);
    otp[15] ^= 1;
    assert(identity_read(otp, uid, &pin) == OTP_NONE);
    otp[15] ^= 1;
    uid[0]++;
    assert(identity_read(otp, uid, &pin) == OTP_NONE);
    return 0;
}
