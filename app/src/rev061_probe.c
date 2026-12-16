/* Rev 0.6.1 SWD bring-up only. Never mux PB3..6 to TIM8 in this image. */
#include "mx_system.h"
#include "ina301_guard.h"
#include "output_config.h"
#include "rev061_math.h"

#if !defined(DIMMER_REV061_PROBE) || HSE_VALUE != 16000000UL
#error Invalid board or oscillator
#endif

#include "rev061_io.h"
static ina301_guard guard;

/* SWD watch window. Only ack_channel (1..4) is a debugger input. */
volatile struct {
    uint32_t stage, cycles, buttons, alerts, blocked, ack_channel, dac_code;
    uint32_t falling_edges[4];
    uint16_t raw[6], current_ma[4];
} rev061;

void rev061_edge(unsigned channel) { ++rev061.falling_edges[channel]; }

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
    if (!mx_adc1_init() || !mx_adc2_init() || !mx_dac1_init() || !rev061_adc_start()) return;
    rev061.stage=4;
    ina301_io io=rev061_adapter(off);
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
        rev061.buttons=rev061_buttons();
        rev061.alerts=rev061_alerts();
        rev061.dac_code=rev061_code();
        if (!rev061_scan(rev061.raw)) return;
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
