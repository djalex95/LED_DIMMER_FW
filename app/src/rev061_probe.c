/* Rev 0.6.1 SWD bring-up only. Never mux PB3..6 to TIM8 in this image. */
#include "mx_system.h"
#include "ina301_guard.h"
#include "output_config.h"
#include "rev061_math.h"

#if !defined(DIMMER_REV061_PROBE) || HSE_VALUE != 16000000UL
#error Invalid board or oscillator
#endif

typedef struct { GPIO_TypeDef *port; unsigned pin; } pad;
static const pad latch[] = {{GPIOB,0},{GPIOC,5},{GPIOA,1},{GPIOA,0}};
static const pad alert[] = {{GPIOB,8},{GPIOB,9},{GPIOC,13},{GPIOD,2}};
static const pad button[] = {{GPIOB,7},{GPIOA,5},{GPIOA,6},{GPIOA,7},{GPIOC,4}};
static hal_adc_handle_t adc2;
static ina301_guard guard;

/* SWD watch window. Only ack_channel (1..4) is a debugger input. */
volatile struct {
    uint32_t stage, cycles, buttons, alerts, blocked, ack_channel, dac_code;
    uint16_t raw[6], current_ma[4];
} rev061;

static void mode(pad p, unsigned value)
{
    unsigned shift = 2u*p.pin;
    p.port->PUPDR &= ~(3u << shift);
    p.port->MODER = (p.port->MODER & ~(3u << shift)) | (value << shift);
}

static void drive(pad p, bool high)
{
    p.port->BSRR = 1u << (p.pin + (high ? 0u : 16u));
}

static uint32_t levels(const pad *pins, unsigned count)
{
    uint32_t bits = 0;
    for (unsigned i=0; i<count; ++i)
        bits |= ((pins[i].port->IDR >> pins[i].pin) & 1u) << i;
    return bits;
}

static bool off(void *ctx, uint32_t mask)
{
    (void)ctx;
    (void)mask;
    GPIOB->BSRR = 0x78u << 16;
    return (GPIOB->MODER & (0xffu << 6)) == (0x55u << 6) &&
           ((GPIOB->ODR | GPIOB->IDR) & 0x78u) == 0;
}

static void pins_init(void)
{
    HAL_RCC_GPIOA_EnableClock();
    HAL_RCC_GPIOB_EnableClock();
    HAL_RCC_GPIOC_EnableClock();
    HAL_RCC_GPIOD_EnableClock();
    GPIOB->BSRR = 0x78u << 16;
    for (unsigned n=3; n<=6; ++n) mode((pad){GPIOB,n},1);
    /* CAN standby, EEPROM write protect and BLE held in reset. */
    drive((pad){GPIOB,14},true);
    mode((pad){GPIOB,14},1);
    drive((pad){GPIOC,8},true);
    mode((pad){GPIOC,8},1);
    GPIOA->OTYPER |= 1u<<15;
    drive((pad){GPIOA,15},false);
    mode((pad){GPIOA,15},1);
    mode((pad){GPIOA,4},3);
    mode((pad){GPIOB,1},3);
    mode((pad){GPIOB,2},3);
    for (unsigned i=0; i<5; ++i) mode(button[i],0);
    for (unsigned i=0; i<4; ++i) {
        mode(alert[i],0);
        drive(latch[i],true);
        latch[i].port->OTYPER |= 1u << latch[i].pin;
        mode(latch[i],1);
    }
}

static bool set_limit(void *ctx, uint16_t ma)
{
    (void)ctx;
    HAL_RCC_DAC1_EnableClock();
    DAC1->MCR = DAC_MCR_HFSEL_0; /* 144 MHz */
    rev061.dac_code = rev061_dac_code(ma);
    DAC1->CR = DAC_CR_EN1;
    DAC1->DHR12R1 = rev061.dac_code;
    return true;
}

static bool ready(void *ctx)
{
    (void)ctx;
    /* Diagnostic settling allowance only. Measure INA_LIMIT on the board. */
    HAL_Delay_NoISR(10);
    return (DAC1->SR & DAC_SR_DAC1RDY) && DAC1->DOR1 == rev061.dac_code;
}

static bool reset_low(void *ctx, uint32_t mask, bool low)
{
    (void)ctx;
    for (unsigned i=0; i<4; ++i)
        if (mask & (1u<<i)) drive(latch[i],!low);
    HAL_Delay_NoISR(1);
    return (levels(latch,4) & mask) == (low ? 0u : mask);
}

static bool hold(void *ctx, uint32_t us)
{
    (void)ctx;
    if (us > 1000u) return false;
    HAL_Delay_NoISR(1);
    return true;
}

static bool read_alerts(void *ctx, uint32_t *mask)
{
    (void)ctx;
    *mask = levels(alert,4);
    rev061.alerts = INA301_ALL ^ *mask;
    return true;
}

static bool init_adc2(void)
{
    hal_adc_config_t cfg = {.resolution=HAL_ADC_RESOLUTION_12_BIT,
                            .sampling_mode=HAL_ADC_SAMPLING_MODE_NORMAL};
    hal_adc_reg_config_t seq = {.trigger_src=HAL_ADC_REG_TRIG_SOFTWARE,
        .sequencer_length=2, .sequencer_discont=HAL_ADC_REG_SEQ_DISCONT_DISABLE,
        .continuous=HAL_ADC_REG_CONV_SINGLE, .overrun=HAL_ADC_REG_OVR_DATA_OVERWRITTEN};
    hal_adc_channel_config_t ch = {.group=HAL_ADC_GROUP_REGULAR, .sequencer_rank=1,
        .sampling_time=HAL_ADC_SAMPLING_TIME_289CYCLES, .input_mode=HAL_ADC_IN_SINGLE_ENDED};
    if (HAL_ADC_Init(&adc2,HAL_ADC2)!=HAL_OK || HAL_ADC_SetConfig(&adc2,&cfg)!=HAL_OK ||
        HAL_ADC_REG_SetConfig(&adc2,&seq)!=HAL_OK ||
        HAL_ADC_SetConfigChannel(&adc2,HAL_ADC_CHANNEL_7,&ch)!=HAL_OK) return false;
    ch.sequencer_rank=2;
    return HAL_ADC_SetConfigChannel(&adc2,HAL_ADC_CHANNEL_8,&ch)==HAL_OK;
}

static bool scan(hal_adc_handle_t *adc, ADC_TypeDef *reg, unsigned first, unsigned count)
{
    reg->ISR = ADC_ISR_OVR | ADC_ISR_EOS | ADC_ISR_EOC;
    if (HAL_ADC_REG_StartConv(adc)!=HAL_OK) return false;
    unsigned i=0;
    for (; i<count; ++i) {
        if (HAL_ADC_REG_PollForConv(adc,5)!=HAL_OK) break;
        rev061.raw[first+i] = HAL_ADC_REG_ReadConversionData(adc);
    }
    return HAL_ADC_REG_StopConv(adc)==HAL_OK && i==count && !(reg->ISR & ADC_ISR_OVR);
}

static void run(void)
{
    rev061.stage=1;
    if (mx_cortex_mpu_init()!=SYSTEM_OK || HAL_Init()!=HAL_OK) return;
    pins_init();
    rev061.stage=2;
    if (!off(NULL,INA301_ALL) || mx_cortex_nvic_init()!=SYSTEM_OK ||
        mx_rcc_init()!=SYSTEM_OK || mx_rcc_peripherals_clock_config()!=SYSTEM_OK ||
        mx_pwr_init()!=SYSTEM_OK || SystemCoreClock!=144000000u) return;
    rev061.stage=3;
    hal_adc_handle_t *adc1=mx_adc1_init();
    if (!adc1 || !init_adc2() || HAL_ADC_Calibrate(adc1)!=HAL_OK ||
        HAL_ADC_Calibrate(&adc2)!=HAL_OK || HAL_ADC_Start(adc1)!=HAL_OK ||
        HAL_ADC_Start(&adc2)!=HAL_OK) return;
    rev061.stage=4;
    ina301_io io={NULL,off,set_limit,ready,reset_low,hold,read_alerts};
    if (!ina301_start(&guard,io,OUTPUT_HW_TRIP_MIN_MA)) return;
    rev061.stage=5;
    for (;;) {
        if (!off(NULL,INA301_ALL) || !ina301_poll(&guard)) return;
        unsigned ack=rev061.ack_channel;
        if (ack) {
            rev061.ack_channel=0;
            if (ack<=4) (void)ina301_ack(&guard,ack-1);
            if (guard.state!=INA301_READY) return;
        }
        rev061.blocked=ina301_blocked(&guard);
        rev061.buttons=levels(button,5)^31u;
        if (!scan(adc1,ADC1,0,4) || !scan(&adc2,ADC2,4,2)) return;
        for (unsigned i=0;i<4;++i)
            rev061.current_ma[i]=rev061_current_ma(rev061.raw[i+2]);
        ++rev061.cycles;
        HAL_Delay(20);
    }
}

int main(void)
{
    rev061.blocked=INA301_ALL;
    run();
    if (rev061.stage>=2) (void)off(NULL,INA301_ALL);
    rev061.blocked=INA301_ALL;
    rev061.stage |= 0x80u;
    for (;;) __WFI();
}
