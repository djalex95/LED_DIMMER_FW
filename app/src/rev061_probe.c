/* Rev 0.6.1 SWD bring-up only. Never mux PB3..6 to TIM8 in this image. */
#include "mx_system.h"
#include "ina301_guard.h"
#include "output_config.h"
#include "rev061_math.h"

#if !defined(DIMMER_REV061_PROBE) || HSE_VALUE != 16000000UL
#error Invalid board or oscillator
#endif

typedef struct { hal_gpio_t port; uint32_t mask; } pad;
#define PAD(name) {name##_PORT, name##_PIN}
static const pad latch[] = {PAD(INA_LATCH_1), PAD(INA_LATCH_2), PAD(INA_LATCH_3), PAD(INA_LATCH_4)};
static const pad alert[] = {PAD(OC_ALERT_1), PAD(OC_ALERT_2), PAD(OC_ALERT_3), PAD(OC_ALERT_4)};
static const pad button[] = {PAD(BTN1), PAD(BTN2), PAD(BTN3), PAD(BTN4), PAD(BTN_LOCAL)};
static ina301_guard guard;

/* SWD watch window. Only ack_channel (1..4) is a debugger input. */
volatile struct {
    uint32_t stage, cycles, buttons, alerts, blocked, ack_channel, dac_code;
    uint32_t falling_edges[4];
    uint16_t raw[6], current_ma[4];
} rev061;

/* EXTI reports edges only. The guard owns all reset and fault decisions. */
void HAL_EXTI_TriggerCallback(hal_exti_handle_t *line, hal_exti_trigger_t trigger)
{
    if (trigger != HAL_EXTI_TRIGGER_FALLING) return;
    if (line == mx_gpio_default_exti8_gethandle()) ++rev061.falling_edges[0];
    else if (line == mx_gpio_default_exti9_gethandle()) ++rev061.falling_edges[1];
    else if (line == mx_gpio_default_exti13_gethandle()) ++rev061.falling_edges[2];
    else if (line == mx_gpio_default_exti2_gethandle()) ++rev061.falling_edges[3];
}

static uint32_t levels(const pad *pins, unsigned count)
{
    uint32_t bits = 0;
    for (unsigned i=0; i<count; ++i)
        if (HAL_GPIO_ReadPin(pins[i].port,pins[i].mask)==HAL_GPIO_PIN_SET) bits |= 1u<<i;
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
    /* The only intentional override of CubeMX: keep TIM8 disconnected. */
    HAL_RCC_GPIOB_EnableClock();
    GPIOB->BSRR = 0x78u << 16;
    GPIOB->PUPDR &= ~(0xffu << 6);
    GPIOB->MODER = (GPIOB->MODER & ~(0xffu << 6)) | (0x55u << 6);
}

static bool set_limit(void *ctx, uint16_t ma)
{
    (void)ctx;
    hal_dac_handle_t *dac=mx_dac1_init();
    rev061.dac_code = rev061_dac_code(ma);
    return dac && HAL_DAC_SetChannelData(dac,HAL_DAC_CHANNEL_1,rev061.dac_code)==HAL_OK &&
           HAL_DAC_StartChannel(dac,HAL_DAC_CHANNEL_1)==HAL_OK;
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
        if (mask & (1u<<i)) HAL_GPIO_WritePin(latch[i].port,latch[i].mask,
                                           low ? HAL_GPIO_PIN_RESET : HAL_GPIO_PIN_SET);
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
    if (mx_gpio_default_init()!=SYSTEM_OK || !off(NULL,INA301_ALL)) return;
    rev061.stage=3;
    hal_adc_handle_t *adc1=mx_adc1_init();
    hal_adc_handle_t *adc2=mx_adc2_init();
    if (!adc1 || !adc2 || HAL_ADC_Calibrate(adc1)!=HAL_OK ||
        HAL_ADC_Calibrate(adc2)!=HAL_OK || HAL_ADC_Start(adc1)!=HAL_OK ||
        HAL_ADC_Start(adc2)!=HAL_OK) return;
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
        if (!scan(adc1,ADC1,0,4) || !scan(adc2,ADC2,4,2)) return;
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
