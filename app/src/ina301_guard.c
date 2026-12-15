/**
 * @file ina301_guard.c
 * @brief Rev 0.6 INA301 sequencing. The Rev 0.5 BTS driver is independent.
 */
#include "ina301_guard.h"
#include "output_config.h"

uint32_t ina301_blocked(const ina301_guard *g) {
    return g && g->state==INA301_READY ? g->faults : INA301_ALL;
}

static bool fail(ina301_guard *g) {
    g->state=INA301_IO_ERROR;
    if(g->io.pwm_off) (void)g->io.pwm_off(g->io.context,INA301_ALL);
    return false;
}

/* RESET low selects transparent mode. Always attempt release, even if an
 * adapter reports a partial GPIO write or a timer failure. */
static bool pulse(ina301_io *io, uint32_t mask) {
    if(!io->limit_ready(io->context)) return false;
    bool held=io->reset_low(io->context,mask,true) &&
              io->delay_us(io->context,INA301_RESET_LOW_US);
    bool released=io->reset_low(io->context,mask,false);
    return held && released;
}

/* A high input may clear software history only on an explicit acknowledgement. */
static bool sample(ina301_guard *g, uint32_t ack) {
    uint32_t high=0;
    ina301_io *io=&g->io;
    if(!io->alert_high(io->context,&high) || (high & ~INA301_ALL)) return fail(g);
    uint32_t active=INA301_ALL & ~high;
    uint32_t fresh=active & ~g->faults;
    g->faults=(g->faults & ~ack) | active;
    if(fresh && !io->pwm_off(io->context,fresh)) return fail(g);
    return true;
}

bool ina301_start(ina301_guard *g, ina301_io io, uint16_t limit_ma) {
    if(!g || g->state!=INA301_COLD) return false;
    g->io=io;
    if(!io.pwm_off || !io.pwm_off(io.context,INA301_ALL) ||
       !io.set_limit || !io.limit_ready || !io.reset_low || !io.delay_us || !io.alert_high ||
       limit_ma<OUTPUT_HW_TRIP_MIN_MA || limit_ma>OUTPUT_HW_TRIP_MAX_MA ||
       !io.set_limit(io.context,limit_ma) || !pulse(&g->io,INA301_ALL)) return fail(g);
    if(!sample(g,0)) return false;
    g->state=INA301_READY;
    return true;
}

bool ina301_poll(ina301_guard *g) {
    return g && g->state==INA301_READY && sample(g,0);
}

bool ina301_ack(ina301_guard *g, unsigned channel) {
    if(!g || g->state!=INA301_READY || channel>=DIMMER_CHANNELS) return false;
    uint32_t bit=1u<<channel;
    bool pending=(g->faults & bit)!=0;
    if(!ina301_poll(g)) return false;
    if(!pending) return (g->faults & bit)==0;
    if(!g->io.pwm_off(g->io.context,bit) || !pulse(&g->io,bit)) return fail(g);
    return sample(g,bit) && !(g->faults & bit);
}
