/**
 * @file output_stage.c
 * @brief Output stage, current measurement and overcurrent protection (see output_stage.h).
 */
#include "output_stage.h"
#include "dimmer_runtime.h"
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
/* Published readings (critical section). */
static output_current reading[DIMMER_CHANNELS];
static uint32_t reading_at[DIMMER_CHANNELS];
static uint16_t vin_mv[2]={OUTPUT_UNKNOWN,OUTPUT_UNKNOWN};

static StaticTask_t tcb;
static StackType_t stack[512];

static uint32_t now_ms(void) { return (uint32_t)(xTaskGetTickCount()*portTICK_PERIOD_MS); }
static bool in_high(unsigned ch) { return ((in_port[ch]->ODR>>in_pin[ch])&1u)!=0u; }
/** @brief Sets DSEL of BTS @p bts so that IS shows channel @p ch. */
static void dsel_set(unsigned ch) {
    bool high=(ch%2u)==0u;
    if(ch<2u) GPIOD->BSRR=high ? 1u<<2 : 1u<<(2+16);
    else GPIOC->BSRR=high ? 1u<<15 : 1u<<(15+16);
}
/** @brief Channel IS of BTS @p bts currently shows (from the DSEL output level). */
static unsigned dsel_channel(unsigned bts) {
    return bts==0u ? (((GPIOD->ODR>>2)&1u) ? 0u : 1u) : (((GPIOC->ODR>>15)&1u) ? 2u : 3u);
}

/* Public API: see output_stage.h. */
uint32_t output_stage_mv(uint16_t raw) { return (uint32_t)raw*ADC_VREF_MV/4095u; }
uint32_t output_stage_is_ma(uint32_t mv) { return mv*BTS_KILIS/DIMMER_IS_RSENSE_OHM; }
uint32_t output_stage_vin_mv(uint32_t mv) { return mv*VIN_DIVIDER; }
uint32_t output_stage_adc_overruns(void) { return adc_overruns; }

bool output_stage_adc_read(uint16_t raw[OUTPUT_AIN_COUNT], unsigned ranks) {
    if(!adc_ok || ranks==0u || ranks>OUTPUT_AIN_COUNT) return false;
    for(unsigned attempt=0; attempt<3u; attempt++) {
        bool ok=true, overrun;
        /* EOC per rank must be read before the next rank overwrites the data register;
           a stopped partial sequence may leave EOC of the next rank set, so clear first. */
        vTaskSuspendAll();
        ADC1->ISR=ADC_ISR_EOC|ADC_ISR_EOS|ADC_ISR_OVR;
        if(HAL_ADC_REG_StartConv(adc)!=HAL_OK) ok=false;
        for(unsigned i=0;ok && i<ranks;i++) {
            if(HAL_ADC_REG_PollForConv(adc,5u)!=HAL_OK) ok=false;
            else raw[i]=(uint16_t)HAL_ADC_REG_ReadConversionData(adc);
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

dimmer_result output_stage_apply(void *ctx, unsigned ch, bool on, uint16_t duty) {
    (void)ctx;
    if(ch>=DIMMER_CHANNELS) return DIMMER_INVALID;
    static const uint32_t enable[DIMMER_CHANNELS]={TIM_CCER_CC1E,TIM_CCER_CC2E,TIM_CCER_CC3E,TIM_CCER_CC4E};
    if(!on) {
        in_port[ch]->BSRR=1u<<(in_pin[ch]+16u);
        switch(ch) { case 0: TIM8->CCR1=0; break; case 1: TIM8->CCR2=0; break; case 2: TIM8->CCR3=0; break; default: TIM8->CCR4=0; break; }
        return DIMMER_OK;
    }
    if(!((released>>ch)&1u) || !((enabled>>ch)&1u)) return DIMMER_NOT_READY;
    uint32_t ccr=(TIM8->ARR+1u)*(uint32_t)(duty>DIMMER_FULL_SCALE ? DIMMER_FULL_SCALE : duty)/DIMMER_FULL_SCALE;
    taskENTER_CRITICAL();
    if(ch<2u) GPIOB->BSRR=1u<<9; else GPIOC->BSRR=1u<<14; /* DEN on: IS diagnosis of this BTS */
    /* First channel of the BTS: point IS at it right away; otherwise the task alternates DSEL. */
    if(!in_high(ch^1u) && !((claimed>>(ch/2u))&1u)) dsel_set(ch);
    switch(ch) { case 0: TIM8->CCR1=ccr; break; case 1: TIM8->CCR2=ccr; break; case 2: TIM8->CCR3=ccr; break; default: TIM8->CCR4=ccr; break; }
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
void output_stage_set_enabled(uint32_t mask) { enabled=mask&((1u<<DIMMER_CHANNELS)-1u); }
uint32_t output_stage_enabled(void) { return enabled; }
void output_stage_current(unsigned ch, output_current *out) {
    if(!out) return;
    memset(out,0,sizeof *out);
    if(ch>=DIMMER_CHANNELS) return;
    if(!in_high(ch)) { out->valid=true; return; } /* off: no load current */
    taskENTER_CRITICAL();
    *out=reading[ch];
    if((uint32_t)(now_ms()-reading_at[ch])>OUTPUT_VALID_MS) out->valid=false;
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
    if(claim) claimed|=1u<<bts; else claimed&=~(1u<<bts);
    taskEXIT_CRITICAL();
}
#endif

/* ------------------------------------------------------------------ measurement task */

/** @brief Supervises one reading of channel @p ch; switches it off and reports a trip if needed. */
static void supervise(unsigned ch, uint32_t peak_mv, uint32_t peak_ma, bool blank, unsigned *over) {
    uint32_t fault=0;
    if(peak_mv>=OUTPUT_IS_SATURATION_MV) fault=DIMMER_FAULT_OVERCURRENT|DIMMER_FAULT_DRIVER;
    else if(peak_ma>trip_ma[ch]) { if(++*over>=TRIP_READINGS) fault=DIMMER_FAULT_OVERCURRENT; }
    else *over=0;
    if(blank || !fault) return;
    in_port[ch]->BSRR=1u<<(in_pin[ch]+16u); /* off at once; the dimmer latches the fault next cycle */
    dimmer_runtime_trip(ch,fault);
    *over=0;
}
/**
 * @brief Measurement task (priority 3, every OUTPUT_PERIOD_MS): burst, publish, supervise, choose DSEL.
 * @param arg Unused.
 */
static void run(void *arg) {
    (void)arg;
    uint32_t on_since[DIMMER_CHANNELS]={0}; bool was_on[DIMMER_CHANNELS]={false};
    unsigned over[DIMMER_CHANNELS]={0};
    unsigned measured[2]={0u,2u};  /* channel the IS pin showed during the last full period */
    bool settled[2]={false,false}; /* DSEL unchanged for a full period */
    TickType_t wake=xTaskGetTickCount();
    for(;;) {
        (void)xTaskDelayUntil(&wake,pdMS_TO_TICKS(OUTPUT_PERIOD_MS));
        uint32_t now=now_ms();
        for(unsigned ch=0;ch<DIMMER_CHANNELS;ch++) {
            bool on=in_high(ch);
            if(on && !was_on[ch]) { on_since[ch]=now; over[ch]=0; }
            was_on[ch]=on;
        }
        /* Burst over more than one PWM period (1 kHz): mean = real average, peak = current while the FET conducts. */
        uint32_t sum[OUTPUT_AIN_COUNT]={0}, peak[2]={0};
        unsigned n=0;
        for(unsigned i=0;i<OUTPUT_BURST;i++) {
            uint16_t raw[OUTPUT_AIN_COUNT];
            if(!output_stage_adc_read(raw,OUTPUT_AIN_COUNT)) break;
            for(unsigned k=0;k<OUTPUT_AIN_COUNT;k++) sum[k]+=raw[k];
            if(raw[OUTPUT_AIN_IS_A]>peak[0]) peak[0]=raw[OUTPUT_AIN_IS_A];
            if(raw[OUTPUT_AIN_IS_B]>peak[1]) peak[1]=raw[OUTPUT_AIN_IS_B];
            n++;
        }
        if(n==OUTPUT_BURST) {
            uint16_t v1=(uint16_t)output_stage_vin_mv(output_stage_mv((uint16_t)(sum[OUTPUT_AIN_VIN1]/n)));
            uint16_t v2=(uint16_t)output_stage_vin_mv(output_stage_mv((uint16_t)(sum[OUTPUT_AIN_VIN2]/n)));
            taskENTER_CRITICAL(); vin_mv[0]=v1; vin_mv[1]=v2; taskEXIT_CRITICAL();
        }
        for(unsigned bts=0;bts<2u;bts++) {
            unsigned a=2u*bts, b=a+1u;
            if((claimed>>bts)&1u) { settled[bts]=false; continue; }
            unsigned ch=dsel_channel(bts);
            if(n==OUTPUT_BURST && settled[bts] && ch==measured[bts] && in_high(ch)) {
                uint32_t mean_mv=output_stage_mv((uint16_t)(sum[OUTPUT_AIN_IS_A+bts]/n)), peak_mv=output_stage_mv((uint16_t)peak[bts]);
                uint32_t mean_ma=output_stage_is_ma(mean_mv), peak_ma=output_stage_is_ma(peak_mv);
                output_current r={(uint16_t)(mean_ma>0xFFFEu ? 0xFFFEu : mean_ma),(uint16_t)(peak_ma>0xFFFEu ? 0xFFFEu : peak_ma),true};
                taskENTER_CRITICAL(); reading[ch]=r; reading_at[ch]=now; taskEXIT_CRITICAL();
                supervise(ch,peak_mv,peak_ma,(uint32_t)(now-on_since[ch])<OUTPUT_BLANK_MS,&over[ch]);
            } else if(n!=OUTPUT_BURST && in_high(ch) && (uint32_t)(now-on_since[ch])>=OUTPUT_BLANK_MS) {
                /* No measurement while ON: unsupervised output is not allowed. */
                in_port[ch]->BSRR=1u<<(in_pin[ch]+16u);
                dimmer_runtime_trip(ch,DIMMER_FAULT_DRIVER);
            }
            /* Next DSEL: with both channels on, switch after each measurement (one period settling, one
               period measuring, so each channel is read every 4 periods); else point at the one that is on. */
            unsigned next=ch;
            if(in_high(a) && in_high(b)) { if(settled[bts]) next=ch==a ? b : a; }
            else if(in_high(a)) next=a;
            else if(in_high(b)) next=b;
            settled[bts]=next==ch;
            measured[bts]=next;
            if(next!=ch) dsel_set(next);
        }
    }
}

bool output_stage_start(void) {
    adc=mx_adc1_gethandle();
    if(adc) {
        (void)HAL_ADC_Calibrate(adc);
        adc_ok=HAL_ADC_Start(adc)==HAL_OK;
    }
    return xTaskCreateStatic(run,"Output",sizeof stack/sizeof stack[0],NULL,3,stack,&tcb)!=NULL;
}
