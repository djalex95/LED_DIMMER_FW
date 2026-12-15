/**
 * @file ina301_guard.h
 * @brief Rev 0.6 INA301 start and per-channel fault acknowledgement (host tested).
 *
 * Zero-initialize once at boot. One owner serializes these operations with PWM
 * writes. An interrupt may wake the owner, but must never pulse RESET. Keep the
 * PWM outputs inhibited until start completes. Clear saved ON requests when a
 * trip is reported. Only a fresh command may turn an acknowledged channel on.
 */
#ifndef INA301_GUARD_H
#define INA301_GUARD_H
#include "dimmer_config.h"
#include <stdbool.h>
#include <stdint.h>

#define INA301_ALL ((1u << DIMMER_CHANNELS) - 1u)
#define INA301_RESET_LOW_US 1u

/** @brief Synchronous board adapter. Bit i selects channel i, starting at zero.
 * All waits must be bounded. A false result disables further acknowledgements.
 */
typedef struct {
    void *context;
    /** Force selected outputs inactive, cancel pending duty and confirm the
     * effective timer state. A preload write alone cannot confirm this. */
    bool (*pwm_off)(void *, uint32_t mask);
    /** Program the shared DAC for the hardware trip current in mA. */
    bool (*set_limit)(void *, uint16_t ma);
    /** Confirm that the DAC and the filtered LIMIT node have settled. */
    bool (*limit_ready)(void *);
    /** Only touch selected RESET pins. true drives low. false releases to the
     * pull-ups and waits for latch mode and valid ALERT levels. */
    bool (*reset_low)(void *, uint32_t mask, bool low);
    /** Hold for at least the requested number of microseconds. */
    bool (*delay_us)(void *, uint32_t us);
    /** Sample all ALERT pins. A set bit means physical high (no alert). */
    bool (*alert_high)(void *, uint32_t *mask);
} ina301_io;

typedef struct {
    ina301_io io;
    uint32_t faults;
    enum { INA301_COLD, INA301_READY, INA301_IO_ERROR } state;
} ina301_guard;

/** @brief Start once with output_config_hw_trip(). True means I/O succeeded.
 * Inspect ina301_blocked() even on success. A persistent ALERT blocks its channel.
 */
bool ina301_start(ina301_guard *, ina301_io, uint16_t limit_ma);
/** @brief Capture simultaneous faults and stop affected PWM. Never resets a latch. */
bool ina301_poll(ina301_guard *);
/** @brief Acknowledge one previously reported fault. False if still blocked.
 * An already clear channel receives no pulse. Other faults remain latched.
 */
bool ina301_ack(ina301_guard *, unsigned channel);
/** @brief Inhibit mask for the PWM owner. All channels before startup or on I/O error. */
uint32_t ina301_blocked(const ina301_guard *);
#endif
