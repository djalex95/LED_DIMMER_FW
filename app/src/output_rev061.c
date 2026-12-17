/* Rev 0.6.1. The control task is the sole owner of the timer, DAC and
 * latches. EXTI may only disconnect a pin and record a falling edge. */
#include "output_rev061.h"
#include "rev061_io.h"
#include "adc_trace.h"
#include "rev061_math.h"
#include "current_average.h"
#include "dimmer_runtime.h"
#include "mx_system.h"
#include "FreeRTOS.h"
#include "task.h"

static ina301_guard guard;
static output_config config;
static volatile uint32_t released, edges;
static uint32_t reported, last_scan;
static bool failed;
static uint16_t level[4], vin[2]={OUTPUT_UNKNOWN,OUTPUT_UNKNOWN};
static uint32_t started[4], measured[4];
static output_current current[4];
static unsigned over[4];

static volatile uint32_t *compare(unsigned i)
{
    switch (i) {
    case 0: return &TIM8->CCR1;
    case 1: return &TIM8->CCR2;
    case 2: return &TIM8->CCR3;
    default: return &TIM8->CCR4;
    }
}

/* PRIMASK, not the RTOS ceiling: EXTI runs at priority zero. */
static void disconnect(unsigned i)
{
    unsigned pin=3u+i, shift=2u*pin;
    GPIOB->BSRR=1u<<(16u+pin);
    GPIOB->MODER=(GPIOB->MODER & ~(3u<<shift)) | (1u<<shift);
}

void rev061_edge(unsigned i)
{
    if (i>=4) return;
    disconnect(i);
    edges |= 1u<<i;
}

void rev061_all_off(void)
{
    uint32_t irq=__get_PRIMASK();
    __disable_irq();
    TIM8->BDTR &= ~TIM_BDTR_MOE;
    TIM8->CCER=0;
    for (unsigned i=0;i<4;i++) disconnect(i);
    __set_PRIMASK(irq);
}

static bool off(void *ctx,uint32_t mask)
{
    (void)ctx;
    bool ok=true;
    uint32_t irq=__get_PRIMASK();
    __disable_irq();
    for (unsigned i=0;i<4;i++) if (mask & (1u<<i)) {
        disconnect(i);
        TIM8->CCER &= ~(TIM_CCER_CC1E<<(4u*i));
        /* Clear both shadow and active CCR without restarting other channels. */
        volatile uint32_t *mode=i<2 ? &TIM8->CCMR1 : &TIM8->CCMR2;
        uint32_t preload=TIM_CCMR1_OC1PE<<(8u*(i&1u));
        *compare(i)=0;
        *mode &= ~preload;
        *compare(i)=0;
        *mode |= preload;
        level[i]=0;
        over[i]=0;
        current[i]=(output_current){0,0,true};
        if (*compare(i) || (GPIOB->IDR & (1u<<(3u+i)))) ok=false;
    }
    __set_PRIMASK(irq);
    return ok;
}

static void fail(void)
{
    rev061_all_off();
    trace_fail();
    failed=true;
    released=0;
    vin[0]=vin[1]=OUTPUT_UNKNOWN;
}

bool output_stage_start(void)
{
    rev061_all_off();
    return SystemCoreClock==144000000u && rev061_adc_start();
}

static uint32_t duty(unsigned i)
{
    return pwm_ccr(pwm_curve_duty(level[i],(config.linear & (1u<<i))!=0),TIM8->ARR+1u);
}

bool rev061_config_allowed(const output_config *cfg)
{
    if (failed || !cfg || !pwm_hz_valid(cfg->pwm_hz)) return false;
    for (unsigned i=0;i<4;i++) if (!output_config_trip_valid(cfg->trip_ma[i])) return false;
    /* Never retune the common threshold or timer under load. */
    if (config.pwm_hz!=cfg->pwm_hz || output_config_hw_trip(&config)!=output_config_hw_trip(cfg))
        for (unsigned i=0;i<4;i++) if (level[i]) return false;
    return true;
}

bool rev061_configure(const output_config *cfg)
{
    if (!rev061_config_allowed(cfg)) return false;
    uint16_t ma=output_config_hw_trip(cfg);
    if (config.pwm_hz!=cfg->pwm_hz) {
        uint16_t psc,arr;
        if (!pwm_timing(144000000u,cfg->pwm_hz,&psc,&arr)) return false;
        rev061_all_off();
        TIM8->CR1 &= ~TIM_CR1_CEN;
        TIM8->PSC=psc;
        TIM8->ARR=arr;
        /* Cube sets active-high PWM1. All pins remain GPIO low until ON. */
        if (!off(NULL,INA301_ALL)) { fail(); return false; }
        TIM8->EGR=TIM_EGR_UG;
        TIM8->CR1 |= TIM_CR1_CEN;
        TIM8->BDTR |= TIM_BDTR_MOE;
    }
    if (guard.state==INA301_COLD) {
        if (!ina301_start(&guard,rev061_adapter(off),ma)) { fail(); return false; }
    } else if (ma!=output_config_hw_trip(&config)) {
        if (!off(NULL,INA301_ALL) || !guard.io.set_limit(NULL,ma) ||
            !guard.io.limit_ready(NULL) || !ina301_poll(&guard)) { fail(); return false; }
    }
    config=*cfg;
    for (unsigned i=0;i<4;i++) if (level[i]) {
        *compare(i)=duty(i);
        current[i].valid=false;
    }
    return true;
}

bool output_stage_release(unsigned i)
{
    if (i>=4) return false;
    taskENTER_CRITICAL();
    bool ok=!failed && guard.state==INA301_READY;
    if (ok) released |= 1u<<i;
    taskEXIT_CRITICAL();
    return ok;
}

uint32_t output_stage_released(void) { return released; }
bool output_stage_has_lock(void) { return true; }

dimmer_result output_stage_apply(void *ctx,unsigned i,bool on,uint16_t value)
{
    (void)ctx;
    if (i>=4) return DIMMER_INVALID;
    uint32_t bit=1u<<i;
    if (!on) {
        if (off(NULL,bit)) return DIMMER_OK;
        fail();
        return DIMMER_IO_ERROR;
    }
    if (failed || !(released & config.enabled & bit)) return DIMMER_NOT_READY;
    if (value<DIMMER_MIN_LIGHT || value>DIMMER_FULL_SCALE) return DIMMER_INVALID;
    uint32_t irq=__get_PRIMASK();
    __disable_irq();
    if ((edges | reported | ina301_blocked(&guard) | rev061_alerts()) & bit) {
        __set_PRIMASK(irq);
        return DIMMER_LOCKED;
    }
    if (!level[i]) started[i]=HAL_GetTick();
    level[i]=value;
    current[i].valid=false;
    *compare(i)=duty(i);
    TIM8->CCER |= TIM_CCER_CC1E<<(4u*i);
    unsigned shift=2u*(3u+i);
    GPIOB->MODER=(GPIOB->MODER & ~(3u<<shift)) | (2u<<shift);
    __set_PRIMASK(irq);
    return DIMMER_OK;
}

dimmer_result rev061_ack(void *ctx,unsigned i)
{
    (void)ctx;
    if (failed || i>=4 || level[i]) return DIMMER_IO_ERROR;
    uint32_t bit=1u<<i;
    if ((edges & bit) || !ina301_ack(&guard,i) || (edges & bit)) return DIMMER_LOCKED;
    reported &= ~bit;
    return DIMMER_OK;
}

static void trip(unsigned i,uint32_t reason)
{
    if (reported & (1u<<i)) return;
    reported |= 1u<<i;
    if (!off(NULL,1u<<i)) fail();
    dimmer_runtime_trip(i,reason);
}

/* One complete period relative to the first scan. Both elapsed time and
 * iteration count are bounded, including a stalled timer. */
static bool measure(uint32_t now)
{
    uint16_t raw[6], peak[4]={0};
    current_period windows[4]={0};
    uint32_t period=TIM8->ARR+1u, gap=period/4u;
    uint32_t elapsed=0, previous=TIM8->CNT;
    unsigned scans=0;
    uint32_t longest=0;
    bool capture=trace_pending();
    uint32_t divider=TIM8->PSC+1u;
    bool active=level[0] || level[1] || level[2] || level[3];
    for (;;) {
        if (++scans>512 || HAL_GetTick()-now>12u) return false;
        if (!rev061_scan(raw)) return false;
        uint32_t tick=TIM8->CNT;
        uint32_t delta=tick>=previous ? tick-previous : period-previous+tick;
        if (delta>longest) longest=delta;
        elapsed+=delta;
        previous=tick;
        trace_sample(raw,capture ? elapsed*divider/144u : 0u);
        if ((!active && !capture) || elapsed>=period) break;
        for (unsigned i=0;i<4;i++) if (level[i]) {
            uint16_t ma=rev061_current_ma(raw[i+2]);
            current_period_sample(&windows[i],elapsed,ma,gap);
            if (ma>peak[i]) peak[i]=ma;
        }
    }
    trace_finish(now);
    for (unsigned i=0;i<2;i++) vin[i]=(uint16_t)(raw[i]*3300u*11u/4095u);
    for (unsigned i=0;i<4;i++) if (level[i]) {
        uint16_t mean=0;
        bool valid=current_period_mean(&windows[i],period,gap,&mean);
        /* A pulse that fits between two scans may have been missed, even
         * when the ADC has a nonzero offset. Still check observed peaks. */
        if (duty(i)<=longest || longest>gap) valid=false;
        current[i]=(output_current){mean,peak[i],valid};
        measured[i]=now;
        if (now-started[i]<OUTPUT_BLANK_MS) continue;
        if (peak[i]>config.trip_ma[i]) {
            if (++over[i]>=2) trip(i,DIMMER_FAULT_OVERCURRENT);
        } else over[i]=0;
    }
    return true;
}

void rev061_service(uint32_t now)
{
    if (!failed && !ina301_poll(&guard)) fail();
    uint32_t irq=__get_PRIMASK();
    __disable_irq();
    uint32_t captured=edges;
    edges=0;
    __set_PRIMASK(irq);
    /* Retain even a short edge which was already high again at the poll. */
    guard.faults |= captured;
    if (!failed) {
        for (unsigned i=0;i<4;i++)
            if (guard.faults & (1u<<i)) trip(i,DIMMER_FAULT_OVERCURRENT);
        if (now-last_scan>=OUTPUT_PERIOD_MS) {
            last_scan=now;
            if (!measure(HAL_GetTick())) fail();
        }
    }
    if (failed) for (unsigned i=0;i<4;i++) trip(i,DIMMER_FAULT_DRIVER);
}

void output_stage_current(unsigned i,output_current *out)
{
    if (!out) return;
    taskENTER_CRITICAL();
    *out=i<4 ? current[i] : (output_current){0};
    if (failed || (i<4 && level[i] && HAL_GetTick()-measured[i]>OUTPUT_VALID_MS)) out->valid=false;
    taskEXIT_CRITICAL();
}

void output_stage_supply(uint16_t *a,uint16_t *b)
{
    taskENTER_CRITICAL();
    if (a) *a=vin[0];
    if (b) *b=vin[1];
    taskEXIT_CRITICAL();
}
