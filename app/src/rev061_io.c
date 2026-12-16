/* Shared board access. Both targets initialize the peripherals via CubeMX2. */
#include "mx_system.h"
#include "rev061_io.h"
#include "rev061_math.h"
#if HSE_VALUE != 16000000UL
#error Invalid oscillator
#endif

static uint32_t dac_code;
static bool running;
typedef struct { hal_gpio_t port; uint32_t mask; } pad;
#define PAD(name) {name##_PORT, name##_PIN}
static const pad latch[] = {PAD(INA_LATCH_1), PAD(INA_LATCH_2), PAD(INA_LATCH_3), PAD(INA_LATCH_4)};
static const pad alert[] = {PAD(OC_ALERT_1), PAD(OC_ALERT_2), PAD(OC_ALERT_3), PAD(OC_ALERT_4)};
static const pad button[] = {PAD(BTN1), PAD(BTN2), PAD(BTN3), PAD(BTN4), PAD(BTN_LOCAL)};
static uint32_t levels(const pad *pins, unsigned count)
{
    uint32_t bits = 0;
    for (unsigned i=0; i<count; ++i)
        if (HAL_GPIO_ReadPin(pins[i].port,pins[i].mask)==HAL_GPIO_PIN_SET) bits |= 1u<<i;
    return bits;
}

static bool set_limit(void *ctx, uint16_t ma)
{
    (void)ctx;
    hal_dac_handle_t *dac=mx_dac1_gethandle();
    dac_code = rev061_dac_code(ma);
    if (!dac || HAL_DAC_SetChannelData(dac,HAL_DAC_CHANNEL_1,dac_code)!=HAL_OK) return false;
    if (!running) running=HAL_DAC_StartChannel(dac,HAL_DAC_CHANNEL_1)==HAL_OK;
    return running;
}

static bool ready(void *ctx)
{
    (void)ctx;
    /* Diagnostic settling allowance only. Measure INA_LIMIT on the board. */
    HAL_Delay_NoISR(10);
    return (DAC1->SR & DAC_SR_DAC1RDY) && DAC1->DOR1 == dac_code;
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
    return true;
}

static bool scan(hal_adc_handle_t *adc, ADC_TypeDef *reg, volatile uint16_t *raw, unsigned count)
{
    reg->ISR = ADC_ISR_OVR | ADC_ISR_EOS | ADC_ISR_EOC;
    if (HAL_ADC_REG_StartConv(adc)!=HAL_OK) return false;
    unsigned i=0;
    for (; i<count; ++i) {
        if (HAL_ADC_REG_PollForConv(adc,5)!=HAL_OK) break;
        raw[i] = HAL_ADC_REG_ReadConversionData(adc);
    }
    return HAL_ADC_REG_StopConv(adc)==HAL_OK && i==count && !(reg->ISR & ADC_ISR_OVR);
}

/* Target-specific edge handling. Only the guard may pulse the reset lines. */
void HAL_EXTI_TriggerCallback(hal_exti_handle_t *line, hal_exti_trigger_t trigger)
{
    if (trigger != HAL_EXTI_TRIGGER_FALLING) return;
    if (line == mx_gpio_default_exti8_gethandle()) rev061_edge(0);
    else if (line == mx_gpio_default_exti9_gethandle()) rev061_edge(1);
    else if (line == mx_gpio_default_exti13_gethandle()) rev061_edge(2);
    else if (line == mx_gpio_default_exti2_gethandle()) rev061_edge(3);
}


ina301_io rev061_adapter(bool (*off)(void *,uint32_t))
{
    return (ina301_io){NULL,off,set_limit,ready,reset_low,hold,read_alerts};
}

bool rev061_adc_start(void)
{
    hal_adc_handle_t *a=mx_adc1_gethandle(), *b=mx_adc2_gethandle();
    return HAL_ADC_Calibrate(a)==HAL_OK && HAL_ADC_Calibrate(b)==HAL_OK &&
           HAL_ADC_Start(a)==HAL_OK && HAL_ADC_Start(b)==HAL_OK;
}

bool rev061_scan(volatile uint16_t raw[6])
{
    /* An interrupt can delay a rank read. Discard the whole pair on overrun. */
    for (unsigned attempt=0;attempt<3;attempt++) {
        if (scan(mx_adc1_gethandle(),ADC1,raw,4) && scan(mx_adc2_gethandle(),ADC2,raw+4,2))
            return true;
        if (!((ADC1->ISR | ADC2->ISR) & ADC_ISR_OVR)) break;
    }
    return false;
}

uint32_t rev061_buttons(void) { return levels(button,5)^31u; }
uint32_t rev061_alerts(void) { return levels(alert,4)^INA301_ALL; }
uint32_t rev061_code(void) { return dac_code; }
