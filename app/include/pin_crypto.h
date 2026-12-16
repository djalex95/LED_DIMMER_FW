#ifndef PIN_CRYPTO_H
#define PIN_CRYPTO_H
#include <stdbool.h>
#include <stdint.h>
#define PIN_PAGE 0x0800c000u
#define PIN_MAILBOX ((volatile pin_mail *)0x2001ffc0u)
#define PIN_READY 0x3259454bu
#define PIN_EMPTY 0x3059454bu
typedef struct { uint32_t state, factory; uint8_t kek[16]; } pin_mail;
void pin_wipe(void *p, unsigned size);
bool pin_prepare(const uint8_t page[48], const uint8_t uid[12], pin_mail *out);
bool pin_resolve(const uint8_t page[48], const uint8_t extra[16], const uint8_t uid[12], pin_mail *out);
void pin_wrap(const uint8_t kek[16], const uint8_t plain[8], uint8_t wrapped[16]);
bool pin_unwrap(const uint8_t kek[16], const uint8_t wrapped[16], uint8_t plain[8]);
#endif
