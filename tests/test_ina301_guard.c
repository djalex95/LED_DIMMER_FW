/**
 * @file test_ina301_guard.c
 * @brief Rev 0.6 startup and independent channel reset with a fake board.
 */
#include "ina301_guard.h"
#include "output_config.h"
#include "rev061_math.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t pwm, preload, latched, persistent, during_pulse;
    uint32_t low, last_mask, held_us;
    unsigned pulses, writes;
    uint16_t limit;
    bool stable;
    char events[64], fail_at;
    size_t count;
} board;

static bool event(board *b, char e) {
    assert(b->count+1u<sizeof b->events);
    b->events[b->count++]=e;
    return b->fail_at!=e;
}
static bool off(void *ctx, uint32_t mask) {
    board *b=ctx;
    assert(mask && !(mask & ~INA301_ALL));
    b->preload &= ~mask;
    if(!event(b,'0')) return false; /* emulate a missing timer update */
    b->pwm &= ~mask;
    return true;
}
static bool set_limit(void *ctx, uint16_t ma) {
    board *b=ctx;
    assert(!b->pwm && !b->preload);
    b->limit=ma;
    ++b->writes;
    return event(b,'D');
}
static bool ready(void *ctx) {
    board *b=ctx;
    assert(b->limit!=0);
    b->stable=event(b,'S');
    return b->stable;
}
static bool reset(void *ctx, uint32_t mask, bool low) {
    board *b=ctx;
    assert(b->stable && !(mask & (b->pwm | b->preload)));
    if(low) {
        assert(!b->low);
        b->last_mask=b->low=mask;
        b->held_us=0;
        ++b->pulses;
        return event(b,'L');
    }
    assert(b->low==mask);
    b->low=0;
    if(b->held_us>=1u) b->latched &= ~mask;
    b->latched |= b->persistent | b->during_pulse;
    return event(b,'H');
}
static bool hold(void *ctx, uint32_t us) {
    board *b=ctx;
    assert(b->low && us>=1u);
    if(!event(b,'W')) return false;
    b->held_us=us;
    return true;
}
static bool alerts(void *ctx, uint32_t *mask) {
    board *b=ctx;
    assert(!b->low && b->stable);
    *mask=INA301_ALL & ~b->latched;
    if(b->fail_at=='X' && b->pulses>1u) return false; /* ACK readback failed */
    if(b->fail_at=='M') *mask|=INA301_ALL+1u; /* invalid GPIO mask */
    return event(b,'A');
}
static ina301_io adapter(board *b) {
    ina301_io io={b,off,set_limit,ready,reset,hold,alerts};
    return io;
}
static void boot(ina301_guard *g, board *b) {
    assert(ina301_blocked(g)==INA301_ALL);
    assert(!ina301_poll(g) && !ina301_ack(g,0));
    b->pwm=b->preload=b->latched=INA301_ALL;
    assert(ina301_start(g,adapter(b),6000u));
    assert(!strcmp(b->events,"0DSLWHA"));
    assert(b->limit==6000u && b->last_mask==INA301_ALL && b->pulses==1);
    assert(!b->pwm && !b->preload && !b->latched && !ina301_blocked(g));
}

/* Cover every combination of concurrent trips and every selected channel. */
static void simultaneous(void) {
    for(uint32_t mask=0;mask<=INA301_ALL;++mask) {
        for(unsigned ch=0;ch<DIMMER_CHANNELS;++ch) {
            ina301_guard g={0};
            board b={0};
            boot(&g,&b);
            uint32_t bit=1u<<ch;
            b.pwm=b.preload=INA301_ALL;
            b.latched=mask;
            assert(ina301_poll(&g) && ina301_blocked(&g)==mask);
            assert(b.pwm==(INA301_ALL & ~mask) && b.preload==b.pwm && b.pulses==1);
            if(mask & bit) b.preload|=bit; /* stale hardware preload must be cancelled again */
            size_t pos=b.count;
            assert(ina301_ack(&g,ch));
            assert(!strcmp(b.events+pos,(mask & bit) ? "A0SLWHA" : "A"));
            assert(b.latched==(mask & ~bit) && ina301_blocked(&g)==b.latched);
            assert(b.pwm==(INA301_ALL & ~mask) && b.preload==b.pwm);
            if(mask & bit) assert(b.last_mask==bit && b.pulses==2);
            else assert(b.pulses==1);
            unsigned before=b.pulses;
            assert(ina301_ack(&g,ch) && b.pulses==before);
            assert(b.writes==1 && !ina301_start(&g,adapter(&b),6000u));
            assert(!ina301_ack(&g,DIMMER_CHANNELS) && b.pulses==before);
        }
    }
}

static void concurrent_and_persistent(void) {
    ina301_guard g={0};
    board b={0};
    b.latched=b.persistent=1u;
    assert(ina301_start(&g,adapter(&b),OUTPUT_HW_TRIP_MIN_MA));
    assert(ina301_blocked(&g)==1u && !ina301_ack(&g,0));
    b.persistent=b.latched=0; /* a high level alone is not an acknowledgement */
    assert(ina301_poll(&g) && ina301_blocked(&g)==1u);
    b.pwm=b.preload=14u;
    b.latched=2u;
    b.during_pulse=4u;
    assert(ina301_ack(&g,0) && b.last_mask==1u);
    assert(ina301_blocked(&g)==6u && b.latched==6u && b.pwm==8u && b.preload==8u);
    b.latched|=8u;
    unsigned before=b.pulses;
    assert(!ina301_ack(&g,3) && b.pulses==before);
    assert(ina301_blocked(&g)==14u && !b.pwm && !b.preload);
    assert(ina301_poll(&g) && b.pulses==before);
}

static void failures(void) {
    for(const char *e="0DSLWHAM";*e;++e) {
        ina301_guard g={0};
        board b={0};
        b.fail_at=*e;
        b.pwm=b.preload=INA301_ALL;
        assert(!ina301_start(&g,adapter(&b),OUTPUT_HW_TRIP_MAX_MA));
        assert(g.state==INA301_IO_ERROR && ina301_blocked(&g)==INA301_ALL);
        assert(!b.low && !ina301_ack(&g,0) && !ina301_poll(&g));
        if(*e=='0' || *e=='D' || *e=='S') assert(!b.pulses);
        if(*e=='0') assert(b.pwm && !b.preload && !b.writes);
    }
    for(const char *e="0SLWHAX";*e;++e) {
        ina301_guard g={0};
        board b={0};
        boot(&g,&b);
        b.latched=2u;
        assert(ina301_poll(&g));
        b.preload=2u;
        b.fail_at=*e;
        assert(!ina301_ack(&g,1) && ina301_blocked(&g)==INA301_ALL);
        assert(!b.low && b.writes==1);
        if(*e=='0' || *e=='S' || *e=='A') assert(b.pulses==1);
        if(*e=='X') assert(b.pulses==2 && !b.latched);
    }
    ina301_guard g={0};
    board b={0};
    assert(!ina301_start(&g,adapter(&b),OUTPUT_HW_TRIP_MIN_MA-1u));
    assert(!b.writes && !b.pulses);
    ina301_guard poll={0};
    board live={0};
    boot(&poll,&live);
    live.pwm=live.preload=live.latched=4u;
    live.fail_at='0';
    assert(!ina301_poll(&poll) && ina301_blocked(&poll)==INA301_ALL);
    assert(!ina301_ack(&poll,2) && live.pulses==1);
    ina301_guard h={0};
    ina301_io bad=adapter(&b);
    bad.alert_high=NULL;
    assert(!ina301_start(&h,bad,6000u) && !b.pulses);
    assert(ina301_blocked(NULL)==INA301_ALL && !ina301_ack(NULL,0));
}

int main(void) {
    assert(rev061_current_ma(0)==0 && rev061_current_ma(4095)==16500);
    assert(rev061_current_ma(1241)==5000);
    assert(rev061_dac_code(0)==0 && rev061_dac_code(65535)==4095);
    assert(rev061_dac_code(2500)==254 && rev061_dac_code(6000)==2034);
    assert(rev061_dac_code(9500)==3814);
    for (uint16_t ma=2501; ma<=9500; ++ma)
        assert(rev061_dac_code(ma)>=rev061_dac_code((uint16_t)(ma-1)));
    simultaneous();
    concurrent_and_persistent();
    failures();
    puts("PASS: effective PWM off, settled threshold, isolated resets and sticky faults");
    return 0;
}
