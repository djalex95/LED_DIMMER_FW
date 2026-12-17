/**
 * @file output_stage.c
 * @brief Output stage, current measurement and overcurrent protection (see output_stage.h).
 */
#include "output_stage.h"
#include "current_average.h"
#include "adc_trace.h"
#include "dimmer_runtime.h"
#include "pwm_curve.h"
#include "mx_adc1.h"
#include "FreeRTOS.h"
#include "task.h"
#include "stm32c5xx.h"
#include <string.h>

/** @brief R_SENSE of the BTS7020 IS pins in ohm (Rev 0.6: R18/R20 = 1.8 kOhm). */
#ifndef DIMMER_IS_RSENSE_OHM
#define DIMMER_IS_RSENSE_OHM 1800u
#endif
/** @brief Bring-up guard: ON only for released channels (CMake DIMMER_BRINGUP_LOCK). */
#ifndef DIMMER_BRINGUP_LOCK
#define DIMMER_BRINGUP_LOCK 1
#endif
/** @brief Typical current sense ratio kILIS of the BTS7020-2EPA. */
#define BTS_KILIS 3700u
/** @brief Supply divider VIN -> VINx_ADC (12 V -> about 1.09 V). */
#define VIN_DIVIDER 11u
/** @brief ADC reference (VREF+ = 3V3) in mV. */
#define ADC_VREF_MV 3300u
/** @brief Readings above the limit in a row that trip a channel. */
#define TRIP_READINGS 2u
/** @brief TIM8 kernel clock (APB2 timer clock, Cube: 144 MHz). */
#define TIM8_CLOCK_HZ 144000000u
/** @brief Fewest and most sequences of one measurement burst (the time limit normally ends it first). */
#define MEAN_INTERVAL_MS 160u
#define BURST_MIN 8u
#define BURST_MAX 2048u

/* BTS input pin of each channel: CH1 IN1_A PB8, CH2 IN0_A PB7, CH3 IN1_B PC13, CH4 IN0_B PE2. */
static GPIO_TypeDef *const in_port[DIMMER_CHANNELS]={GPIOB,GPIOB,GPIOC,GPIOE};
static const unsigned in_pin[DIMMER_CHANNELS]={8u,7u,13u,2u};

static hal_adc_handle_t *adc;
static volatile bool adc_ok;
static volatile uint32_t adc_overruns;
static volatile uint32_t released=DIMMER_BRINGUP_LOCK ? 0u : (1u<<DIMMER_CHANNELS)-1u;
static volatile uint16_t trip_ma[DIMMER_CHANNELS]={OUTPUT_TRIP_DEFAULT_MA,OUTPUT_TRIP_DEFAULT_MA,OUTPUT_TRIP_DEFAULT_MA,OUTPUT_TRIP_DEFAULT_MA};
static volatile uint32_t claimed; /* bit b = BTS b claimed by the debug console */
static volatile uint32_t enabled=(1u<<DIMMER_CHANNELS)-1u;
static volatile uint32_t linear;                 /* bit i = channel i uses the linear curve */
static volatile uint16_t pwm_hz=PWM_HZ_DEFAULT;  /* frequency TIM8 runs with */
static uint16_t level_of[DIMMER_CHANNELS];       /* last applied ON level (control task) */
/* Normally gate DEN inside the pulse to avoid BTS voltage droop. A direct
 * time average needs a settled, uninterrupted cycle including the off phase.
 * Limit these captures to one period plus settling, with an ISR cutoff. */
static volatile unsigned capture[2]; /* 2 armed, 1 sampling, 0 off */
static volatile uint32_t epoch[DIMMER_CHANNELS]; /* OFF invalidates an in-flight burst */
static volatile uint32_t timing_revision;
/** @brief Timing of the measuring window inside a pulse, in microseconds. */
#define SENSE_DELAY_US  15u  /* after the pulse start: P-FET on, load current flowing */
#define SENSE_SETTLE_US 60u  /* after DEN high: IS settled (datasheet tsIS(ON) up to 60 us) */
#define SENSE_END_US    15u  /* DEN low this long before the pulse ends */
/* Published readings (critical section). */
static output_current reading[DIMMER_CHANNELS];
static uint32_t reading_at[DIMMER_CHANNELS];
static uint16_t vin_mv[2]={OUTPUT_UNKNOWN,OUTPUT_UNKNOWN};

static StaticTask_t tcb;
static StackType_t stack[512];

static volatile int dsel_hold=-1; /* debug: channel whose BTS keeps DSEL fixed, -1 = alternate */
static bool held(unsigned bts) { int h=dsel_hold; return h>=0 && (unsigned)h/2u==bts; }
static uint32_t now_ms(void) { return (uint32_t)(xTaskGetTickCount()*portTICK_PERIOD_MS); }
static bool in_high(unsigned ch) { return ((in_port[ch]->ODR>>in_pin[ch])&1u)!=0u; }
/** @brief Sets DSEL of BTS @p bts so that IS shows channel @p ch. */
static void dsel_set(unsigned ch) {
    bool high=(ch%2u)==0u;
    if(ch<2u) GPIOD->BSRR=high ? 1u<<2 : 1u<<(2+16);
    else GPIOC->BSRR=high ? 1u<<15 : 1u<<(15+16);
}

/* Public API: see output_stage.h. */
uint32_t output_stage_mv(uint16_t raw) { return (uint32_t)raw*ADC_VREF_MV/4095u; }
uint32_t output_stage_is_ma(uint32_t mv) { return mv*BTS_KILIS/DIMMER_IS_RSENSE_OHM; }
uint32_t output_stage_vin_mv(uint32_t mv) { return mv*VIN_DIVIDER; }
uint32_t output_stage_adc_overruns(void) { return adc_overruns; }

/* IS_A and IS_B are ranks 3 and 4. Timestamp each conversion separately
 * so the VIN conversions do not consume the usable part of a short pulse. */
typedef struct { uint32_t begin,end; bool in_capture; } sample_time;
static bool adc_read(uint16_t raw[OUTPUT_AIN_COUNT],unsigned ranks,sample_time *stamp) {
    if(!adc_ok || ranks==0u || ranks>OUTPUT_AIN_COUNT) return false;
    for(unsigned attempt=0; attempt<3u; attempt++) {
        bool ok=true, overrun;
        /* EOC per rank must be read before the next rank overwrites the data register;
           a stopped partial sequence may leave EOC of the next rank set, so clear first. */
        vTaskSuspendAll();
        ADC1->ISR=ADC_ISR_EOC|ADC_ISR_EOS|ADC_ISR_OVR;
        if(HAL_ADC_REG_StartConv(adc)!=HAL_OK) ok=false;
        for(unsigned i=0;ok && i<ranks;i++) {
            sample_time *t=stamp && i>=OUTPUT_AIN_IS_A ? &stamp[i-OUTPUT_AIN_IS_A] : NULL;
            if(t) {
                t->in_capture=capture[i-OUTPUT_AIN_IS_A]==1u;
                t->begin=TIM8->CNT;
            }
            if(HAL_ADC_REG_PollForConv(adc,5u)!=HAL_OK) ok=false;
            else raw[i]=(uint16_t)HAL_ADC_REG_ReadConversionData(adc);
            if(t) {
                t->end=TIM8->CNT;
                t->in_capture=t->in_capture && capture[i-OUTPUT_AIN_IS_A]==1u;
            }
        }
        (void)HAL_ADC_REG_StopConv(adc);
        overrun=(ADC1->ISR&ADC_ISR_OVR)!=0u;
        (void)xTaskResumeAll();
        if(!ok) return false;
        if(!overrun) return true;
        adc_overruns++;
    }
    return false;
}

bool output_stage_adc_read(uint16_t raw[OUTPUT_AIN_COUNT],unsigned ranks) {
    return adc_read(raw,ranks,NULL);
}

/**
 * @brief Sets the on-time of channel @p ch to @p on timer counts (preloaded: takes effect with the next period).
 *
 * TIM8 runs in PWM mode 2: the output is active from CNT = CCR to the end of the period, so every pulse ends
 * at the update event and the period starts with the common off phase in which DSEL is switched.
 * on = 0 gives CCR = period (never active), on >= period gives CCR = 0 (always active).
 */
static void ccr_set(unsigned ch, uint32_t on) {
    uint32_t period=TIM8->ARR+1u, v=on>=period ? 0u : period-on;
    switch(ch) { case 0: TIM8->CCR1=v; break; case 1: TIM8->CCR2=v; break; case 2: TIM8->CCR3=v; break; default: TIM8->CCR4=v; break; }
}
/** @brief Recomputes the compare values of all channels (new curve or period); BTS claimed by the debug console stay. */
static void ccr_refresh(void) {
    for(unsigned ch=0;ch<DIMMER_CHANNELS;ch++) {
        if((claimed>>(ch/2u))&1u) continue;
        if(in_high(ch) && level_of[ch]) ccr_set(ch,pwm_ccr(pwm_curve_duty(level_of[ch],((linear>>ch)&1u)!=0u),TIM8->ARR+1u));
        else ccr_set(ch,0); /* off: CCR must follow a longer period */
    }
}
/** @brief Loads PSC/ARR for @p hz (preloaded) and rescales the ON channels. */
static bool timing_set(uint32_t hz) {
    uint16_t psc, arr;
    if(!pwm_timing(TIM8_CLOCK_HZ,hz,&psc,&arr)) return false;
    taskENTER_CRITICAL();
    TIM8->PSC=psc; TIM8->ARR=arr; pwm_hz=(uint16_t)hz; timing_revision++;
    ccr_refresh();
    taskEXIT_CRITICAL();
    return true;
}

dimmer_result output_stage_apply(void *ctx, unsigned ch, bool on, uint16_t duty) {
    (void)ctx;
    if(ch>=DIMMER_CHANNELS) return DIMMER_INVALID;
    static const uint32_t enable[DIMMER_CHANNELS]={TIM_CCER_CC1E,TIM_CCER_CC2E,TIM_CCER_CC3E,TIM_CCER_CC4E};
    if(!on) {
        in_port[ch]->BSRR=1u<<(in_pin[ch]+16u);
        ccr_set(ch,0); level_of[ch]=0; epoch[ch]++; reading[ch].valid=false;
        return DIMMER_OK;
    }
    if(!((released>>ch)&1u) || !((enabled>>ch)&1u) || ((claimed>>(ch/2u))&1u)) return DIMMER_NOT_READY;
    taskENTER_CRITICAL();
    if(!in_high(ch)) epoch[ch]++; /* start a fresh blanking interval, including after idle */
    level_of[ch]=duty;
    uint32_t ccr=pwm_ccr(pwm_curve_duty(duty,((linear>>ch)&1u)!=0u),TIM8->ARR+1u);
    ccr_set(ch,ccr);
    TIM8->CCER|=enable[ch]; TIM8->BDTR|=TIM_BDTR_MOE; TIM8->CR1|=TIM_CR1_CEN;
    in_port[ch]->BSRR=1u<<in_pin[ch];
    taskEXIT_CRITICAL();
    return DIMMER_OK;
}

bool output_stage_release(unsigned ch) {
    if(ch>=DIMMER_CHANNELS) return false;
    taskENTER_CRITICAL(); released|=1u<<ch; taskEXIT_CRITICAL();
    return true;
}
uint32_t output_stage_released(void) { return released; }
bool output_stage_has_lock(void) { return DIMMER_BRINGUP_LOCK!=0; }
bool output_stage_set_trip(unsigned ch, uint32_t ma) {
#if defined(DIMMER_DEBUG_UART) && DIMMER_DEBUG_UART
    const uint32_t min=1u; /* bench tests with small loads */
#else
    const uint32_t min=OUTPUT_TRIP_MIN_MA;
#endif
    if(ch>=DIMMER_CHANNELS || ma<min || ma>OUTPUT_TRIP_MAX_MA) return false;
    trip_ma[ch]=(uint16_t)ma;
    return true;
}
uint16_t output_stage_trip(unsigned ch) { return ch<DIMMER_CHANNELS ? trip_ma[ch] : 0u; }
static volatile uint16_t hw_trip_ma=OUTPUT_TRIP_DEFAULT_MA+OUTPUT_HW_TRIP_MARGIN_MA;
/* Rev 0.5 (BTS7020): no hardware limit, value only kept. Rev 0.6: OC_DAC (PA4) -> INA_LIMIT. */
void output_stage_set_hw_trip(uint32_t ma) { if(ma>=OUTPUT_HW_TRIP_MIN_MA && ma<=OUTPUT_HW_TRIP_MAX_MA) hw_trip_ma=(uint16_t)ma; }
uint16_t output_stage_hw_trip(void) { return hw_trip_ma; }
void output_stage_set_enabled(uint32_t mask) { enabled=mask&((1u<<DIMMER_CHANNELS)-1u); }
uint32_t output_stage_enabled(void) { return enabled; }
void output_stage_set_linear(uint32_t mask) {
    taskENTER_CRITICAL(); linear=mask&((1u<<DIMMER_CHANNELS)-1u); ccr_refresh(); taskEXIT_CRITICAL();
}
void output_stage_pwm_write(unsigned ch, uint32_t on) { if(ch<DIMMER_CHANNELS) ccr_set(ch,on); }
uint32_t output_stage_pwm_on(unsigned ch) {
    if(ch>=DIMMER_CHANNELS) return 0;
    uint32_t ccr=ch==0u ? TIM8->CCR1 : ch==1u ? TIM8->CCR2 : ch==2u ? TIM8->CCR3 : TIM8->CCR4, period=TIM8->ARR+1u;
    return ccr>=period ? 0u : period-ccr;
}
void output_stage_dsel_hold(int ch) { dsel_hold=ch>=0 && ch<(int)DIMMER_CHANNELS ? ch : -1; }
bool output_stage_set_pwm_hz(uint32_t hz) { return hz==pwm_hz || timing_set(hz); }
uint16_t output_stage_pwm_hz(void) { return pwm_hz; }
void output_stage_current(unsigned ch, output_current *out) {
    if(!out) return;
    memset(out,0,sizeof *out);
    if(ch>=DIMMER_CHANNELS) return;
    taskENTER_CRITICAL();
    if(!in_high(ch)) out->valid=true; /* commanded off */
    else {
        *out=reading[ch];
        if((uint32_t)(now_ms()-reading_at[ch])>OUTPUT_VALID_MS) out->valid=false;
    }
    taskEXIT_CRITICAL();
}
void output_stage_supply(uint16_t *v1, uint16_t *v2) {
    taskENTER_CRITICAL();
    if(v1) *v1=vin_mv[0];
    if(v2) *v2=vin_mv[1];
    taskEXIT_CRITICAL();
}
#if defined(DIMMER_DEBUG_UART) && DIMMER_DEBUG_UART
void output_stage_debug_claim(unsigned bts, bool claim) {
    if(bts>1u) return;
    taskENTER_CRITICAL();
    capture[bts]=0;
    for(unsigned i=2u*bts;i<2u*bts+2u;i++) { epoch[i]++; reading[i].valid=false; }
    if(claim) claimed|=1u<<bts; else claimed&=~(1u<<bts);
    taskEXIT_CRITICAL();
}
#endif

/* ------------------------------------------------------------------ measurement task */

/** @brief TIM8 update: lower DEN unless starting a full capture or claimed by debug. */
void TIM8_UPD_IRQHandler(void) {
    TIM8->SR=~TIM_SR_UIF;
    uint32_t own=~claimed;
    for(unsigned b=0;b<2u;b++) {
        if(capture[b] && --capture[b]) own&=~(1u<<b);
    }
    if(own&1u) GPIOB->BSRR=1u<<(9+16);
    if(own&2u) GPIOC->BSRR=1u<<(14+16);
}

/** @brief Supervises one reading of channel @p ch; switches it off and reports a trip if needed. */
static void supervise(unsigned ch, uint32_t peak_mv, uint32_t peak_ma, bool blank, unsigned *over) {
    if(blank) { *over=0; return; }
    uint32_t fault=0;
    if(peak_mv>=OUTPUT_IS_SATURATION_MV) fault=DIMMER_FAULT_OVERCURRENT|DIMMER_FAULT_DRIVER;
    else if(peak_ma>trip_ma[ch]) { if(++*over>=TRIP_READINGS) fault=DIMMER_FAULT_OVERCURRENT; }
    else *over=0;
    if(!fault) return;
    in_port[ch]->BSRR=1u<<(in_pin[ch]+16u); /* off at once; the dimmer latches the fault next cycle */
    dimmer_runtime_trip(ch,fault);
    *over=0;
}
/** @brief Timer counts of @p us microseconds at the current prescaler. */
static uint32_t us_counts(uint32_t us) { return (uint32_t)((uint64_t)TIM8_CLOCK_HZ*us/((uint64_t)(TIM8->PSC+1u)*1000000u)); }
/** @brief Compare value of channel @p ch (PWM mode 2: pulse from CCR to the end of the period). */
static uint32_t ccr_of(unsigned ch) { return ch==0u ? TIM8->CCR1 : ch==1u ? TIM8->CCR2 : ch==2u ? TIM8->CCR3 : TIM8->CCR4; }
/** @brief DEN of BTS @p bts. */
static void den_set(unsigned bts, bool on) {
    if(bts==0u) GPIOB->BSRR=on ? 1u<<9 : 1u<<(9+16);
    else GPIOC->BSRR=on ? 1u<<14 : 1u<<(14+16);
}
/* Priority 3. Alternate between active channels of each BTS. Measure a
 * complete period for telemetry and whenever a gated window cannot fit. */
static void run(void *arg) {
    (void)arg;
    typedef struct { uint32_t epoch, since; unsigned over; } current_watch;
    current_watch watch[DIMMER_CHANNELS]={0};
    uint32_t mean_at[DIMMER_CHANNELS]={0};
    unsigned turn[2]={0u,2u}; /* channel measured next when both channels of a BTS are on */
    TickType_t wake=xTaskGetTickCount();
    for(;;) {
        uint32_t hz=pwm_hz, burst_ms=(3000u+hz-1u)/hz; /* at most three PWM periods */
        uint32_t interval=burst_ms*4u>OUTPUT_PERIOD_MS ? burst_ms*4u : OUTPUT_PERIOD_MS;
        (void)xTaskDelayUntil(&wake,pdMS_TO_TICKS(interval));
        uint32_t now=now_ms(), revision=timing_revision;
        for(unsigned ch=0;ch<DIMMER_CHANNELS;ch++) {
            if(watch[ch].epoch!=epoch[ch] || !in_high(ch)) {
                watch[ch]=(current_watch){epoch[ch],now,0};
                mean_at[ch]=now-MEAN_INTERVAL_MS;
            }
        }
        /* Plan the window of each BTS. */
        bool timed=(TIM8->CR1&TIM_CR1_CEN)!=0u;
        uint32_t period=TIM8->ARR+1u, delay=us_counts(SENSE_DELAY_US), settle=us_counts(SENSE_SETTLE_US), end_gap=us_counts(SENSE_END_US);
        int k[2]={-1,-1}; unsigned phase[2]={0,0}; /* 0 none, 1 waiting, 2 DEN high, 3 done */
        uint32_t t_den[2]={0,0}, t_to[2]={0,0}, den_at[2]={0,0};
        bool whole[2]={false,false};
        current_period block[2]={0};
        uint32_t gap=us_counts(65u), margin=us_counts(5u);
        for(unsigned bts=0;bts<2u;bts++) {
            unsigned a=2u*bts, b=a+1u;
            if(!timed || ((claimed>>bts)&1u)) continue;
            int ch=-1;
            if(held(bts)) ch=in_high((unsigned)dsel_hold) ? dsel_hold : -1;
            else if(in_high(a) && in_high(b)) { ch=(int)turn[bts]; turn[bts]=turn[bts]==a ? b : a; }
            else if(in_high(a)) ch=(int)a;
            else if(in_high(b)) ch=(int)b;
            if(ch<0) continue;
            uint32_t start=ccr_of((unsigned)ch);
            /* Rev 0.5: skip DEN if no conversion can start after the delay.
             * Keep the selected channel in k so the missing sample invalidates
             * its previous reading without changing the PWM output. */
            k[bts]=ch;
            if(start+delay>=period) continue;
            whole[bts]=start+delay+settle+end_gap+us_counts(20u)>=period || now-mean_at[ch]>=MEAN_INTERVAL_MS;
            den_set(bts,false); dsel_set((unsigned)ch);
            phase[bts]=1u; t_den[bts]=start+delay; t_to[bts]=period-end_gap;
        }
        uint32_t sum[OUTPUT_AIN_COUNT]={0}, is_peak[2]={0,0};
        unsigned is_n[2]={0,0}, n=0; bool adc_failed=false;
        /* TIM8 can be stopped before the first ON. Use the same free-running
         * CPU clock as the UART trace, without resetting its counter. */
        bool snapshot=trace_pending();
        uint32_t origin=0, duration=0;
        if(snapshot) {
            DCB->DEMCR|=DCB_DEMCR_TRCENA_Msk;
            DWT->CTRL|=DWT_CTRL_CYCCNTENA_Msk;
            if((DWT->CTRL&DWT_CTRL_NOCYCCNT_Msk) || !(DWT->CTRL&DWT_CTRL_CYCCNTENA_Msk)) {
                trace_fail();
                snapshot=false;
            } else {
                duration=TIM8_CLOCK_HZ/pwm_hz;
                origin=DWT->CYCCNT;
            }
        }
        TickType_t burst_start=xTaskGetTickCount();
        for(;;) {
            for(unsigned bts=0;bts<2u;bts++) {
                if(whole[bts]) {
                    /* Arm only near the end of the prior cycle. The ISR holds
                     * DEN through exactly one rollover and clears it at the next. */
                    if(phase[bts]==1u) {
                        taskENTER_CRITICAL();
                        uint32_t cnt=TIM8->CNT;
                        if(cnt+settle+margin<period && cnt+settle+gap>=period &&
                           !(TIM8->SR&TIM_SR_UIF) && revision==timing_revision) {
                            capture[bts]=2;
                            den_set(bts,true);
                            phase[bts]=2;
                        }
                        taskEXIT_CRITICAL();
                    } else if(phase[bts]==2u && !capture[bts]) phase[bts]=3;
                } else if(phase[bts]==1u) {
                    taskENTER_CRITICAL(); /* check and raise together: never leave DEN high into the off phase */
                    uint32_t cnt=TIM8->CNT;
                    if(cnt>=t_den[bts] && cnt+settle<t_to[bts]) { den_set(bts,true); den_at[bts]=cnt; phase[bts]=2u; }
                    taskEXIT_CRITICAL();
                } else if(phase[bts]==2u) {
                    uint32_t cnt=TIM8->CNT;
                    if(cnt>=t_to[bts] || cnt<den_at[bts]) { den_set(bts,false); phase[bts]=is_n[bts] ? 3u : 1u; }
                }
            }
            uint16_t raw[OUTPUT_AIN_COUNT];
            sample_time stamp[2];
            if(!adc_read(raw,OUTPUT_AIN_COUNT,stamp)) { adc_failed=true; break; }
            if(snapshot) {
                uint32_t elapsed=DWT->CYCCNT-origin;
                trace_sample(raw,elapsed/(TIM8_CLOCK_HZ/1000000u));
                if(elapsed>=duration || n+1u>=512u) {
                    trace_finish(now);
                    snapshot=false;
                }
            } else trace_sample(raw,0);
            for(unsigned i=0;i<OUTPUT_AIN_COUNT;i++) sum[i]+=raw[i];
            n++;
            for(unsigned bts=0;bts<2u;bts++) {
                uint32_t c0=stamp[bts].begin,c1=stamp[bts].end;
                if(phase[bts]!=2u || c1<c0) continue;
                uint16_t v=raw[OUTPUT_AIN_IS_A+bts];
                if(whole[bts]) {
                    if(!stamp[bts].in_capture || c1-c0>gap) continue;
                    current_period_sample(&block[bts],(c0+c1)/2u,v,gap);
                    /* Require an actual conversion in the active pulse. A
                     * complete series of off-phase samples is not supervision. */
                    if(c0<t_den[bts]) continue;
                } else if(c0<den_at[bts]+settle || c1>=t_to[bts]) continue;
                is_n[bts]++;
                if(v>is_peak[bts]) is_peak[bts]=v;
            }
            bool busy=phase[0]==1u || phase[0]==2u || phase[1]==1u || phase[1]==2u;
            if(!busy && !snapshot && n>=BURST_MIN) break;
            /* Safety limits (long preemption): keep what was measured. */
            if(n>=BURST_MAX || (xTaskGetTickCount()-burst_start)>pdMS_TO_TICKS(burst_ms+2u)) break;
        }
        for(unsigned bts=0;bts<2u;bts++) if(phase[bts]) { capture[bts]=0; den_set(bts,false); }
        bool burst_ok=!adc_failed && n>=BURST_MIN;
        if(!burst_ok || snapshot) trace_fail();
        else trace_finish(now);
        if(burst_ok) {
            uint16_t v1=(uint16_t)output_stage_vin_mv(output_stage_mv((uint16_t)(sum[OUTPUT_AIN_VIN1]/n)));
            uint16_t v2=(uint16_t)output_stage_vin_mv(output_stage_mv((uint16_t)(sum[OUTPUT_AIN_VIN2]/n)));
            taskENTER_CRITICAL(); vin_mv[0]=v1; vin_mv[1]=v2; taskEXIT_CRITICAL();
        }
        for(unsigned bts=0;bts<2u;bts++) {
            if(k[bts]<0) continue;
            unsigned ch=(unsigned)k[bts];
            if(!burst_ok || !is_n[bts]) {
                taskENTER_CRITICAL();
                reading[ch].valid=false;
                taskEXIT_CRITICAL();
                mean_at[ch]=now-MEAN_INTERVAL_MS;
                continue;
            }
            current_watch *w=&watch[ch];
            uint32_t peak_mv=output_stage_mv((uint16_t)is_peak[bts]), peak_ma=output_stage_is_ma(peak_mv);
            uint16_t raw_mean=0;
            bool valid=whole[bts] && current_period_mean(&block[bts],period,gap,&raw_mean);
            uint32_t mean_ma=output_stage_is_ma(output_stage_mv(raw_mean));
            taskENTER_CRITICAL();
            if(in_high(ch) && w->epoch==epoch[ch] && revision==timing_revision) {
                if(whole[bts]) {
                    reading[ch]=(output_current){(uint16_t)mean_ma,(uint16_t)peak_ma,valid};
                    reading_at[ch]=now;
                    if(valid) mean_at[ch]=now;
                }
                supervise(ch,peak_mv,peak_ma,now-w->since<OUTPUT_BLANK_MS,&w->over);
            }
            taskEXIT_CRITICAL();
        }
        /* A missing pulse sample is expected at low brightness. Only a
         * failed ADC burst triggers this driver fault on the BTS board. */
        if(!burst_ok) for(unsigned ch=0;ch<DIMMER_CHANNELS;ch++) {
            current_watch *w=&watch[ch];
            taskENTER_CRITICAL();
            if(!((claimed>>(ch/2u))&1u) && in_high(ch) && w->epoch==epoch[ch] &&
               now-w->since>=OUTPUT_BLANK_MS) {
                in_port[ch]->BSRR=1u<<(in_pin[ch]+16u);
                dimmer_runtime_trip(ch,DIMMER_FAULT_DRIVER);
            }
            taskEXIT_CRITICAL();
        }
    }
}

bool output_stage_start(void) {
    /* Glitch-free changes: compare values and period take effect at the next update event. */
    TIM8->CR1|=TIM_CR1_ARPE;
    TIM8->CCMR1|=TIM_CCMR1_OC1PE|TIM_CCMR1_OC2PE;
    TIM8->CCMR2|=TIM_CCMR2_OC3PE|TIM_CCMR2_OC4PE;
    /* Before the scheduler runs: no critical section here (it would keep interrupts off until the start). */
    uint16_t psc, arr;
    if(pwm_timing(TIM8_CLOCK_HZ,PWM_HZ_DEFAULT,&psc,&arr)) { TIM8->PSC=psc; TIM8->ARR=arr; pwm_hz=PWM_HZ_DEFAULT; }
    /* All channels off (CCR = period) and loaded before PWM mode 2 is selected: CCR 0 would be ON there. */
    for(unsigned ch=0;ch<DIMMER_CHANNELS;ch++) ccr_set(ch,0);
    TIM8->EGR=TIM_EGR_UG; /* load PSC/ARR/CCR now (outputs are off) */
    /* PWM mode 2: pulse at the end of the period, see ccr_set. */
    TIM8->CCMR1=(TIM8->CCMR1&~(TIM_CCMR1_OC1M|TIM_CCMR1_OC2M))|(7u<<TIM_CCMR1_OC1M_Pos)|(7u<<TIM_CCMR1_OC2M_Pos); /* OCxM = 0111 */
    TIM8->CCMR2=(TIM8->CCMR2&~(TIM_CCMR2_OC3M|TIM_CCMR2_OC4M))|(7u<<TIM_CCMR2_OC3M_Pos)|(7u<<TIM_CCMR2_OC4M_Pos);
    TIM8->SR=~TIM_SR_UIF;
    TIM8->DIER|=TIM_DIER_UIE; /* DEN cutoff, see TIM8_UPD_IRQHandler */
    NVIC_SetPriority(TIM8_UPD_IRQn,configLIBRARY_LOWEST_INTERRUPT_PRIORITY);
    NVIC_EnableIRQ(TIM8_UPD_IRQn);
    adc=mx_adc1_gethandle();
    if(adc) {
        (void)HAL_ADC_Calibrate(adc);
        adc_ok=HAL_ADC_Start(adc)==HAL_OK;
    }
    return xTaskCreateStatic(run,"Output",sizeof stack/sizeof stack[0],NULL,3,stack,&tcb)!=NULL;
}
