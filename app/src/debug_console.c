/**
 * @file debug_console.c
 * @brief Debug UART console for hardware bring-up (see debug_console.h, docs/DEBUG_UART.md).
 *
 * USART2 (PA2 TX, PA3 RX, J11) is configured by the Cube code (mx_usart2_uart_init(),
 * 115200 8N1). This module only adds:
 * - TX: ring buffer (2 KiB) sent with HAL_UART_Transmit_IT(); a full buffer drops the
 *   whole line and counts it, it never blocks. All output is produced by the console
 *   task itself, other tasks are only observed (state snapshots, pins).
 * - RX: one byte at a time with HAL_UART_Receive_IT() into a small ring buffer.
 * - USART2 interrupt at the lowest priority (15), masked by FreeRTOS critical sections.
 * - Console task (priority 1, below storage/CAN/control): start banner, line input,
 *   commands (debug_cmd.c), event log (buttons, channel states, storage, CAN) and an
 *   optional periodic status line.
 * The ADC is read only here (polling, scheduler suspended for the 4 conversions);
 * no other module uses ADC1 yet.
 *
 * Bench helpers for the first boards (debug builds only):
 * - "ble": drives /RESET (PA15) and UART_ENABLE (PC10, active low) of the Proteus IV and
 *   talks to it on USART1 by register polling (hardware RTS/CTS stays on), see the
 *   Proteus-IV user manual: frame 0x02 CMD LEN_L LEN_H payload XOR.
 * - "load": switches one channel really on (BTS IN + DEN, TIM8 duty) for at most
 *   LOAD_TIMEOUT_MS, supervised every console cycle (10 ms) by the IS reading. It
 *   bypasses the dimmer controller; any OFF of the dimmer for that channel ends it.
 * - "unlock": lifts the bring-up guard of one channel until the next reset, so the
 *   dimmer (buttons, ch, CAN, restore) really switches it. While the channel is ON the
 *   console checks its IS reading every cycle (10 ms) and trips the channel through
 *   dimmer_runtime_trip() above the limit or on IS saturation. One unlocked channel per
 *   BTS7020, because DSEL selects only one IS reading.
 */
#include "debug_console.h"
#if defined(DIMMER_DEBUG_UART) && DIMMER_DEBUG_UART
#include "debug_cmd.h"
#include "dimmer_runtime.h"
#include "dimmer_version.h"
#include "can_runtime.h"
#include "settings_store.h"
#include "mx_usart2.h"
#include "mx_adc1.h"
#include "FreeRTOS.h"
#include "task.h"
#include "stm32c5xx.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/** @brief R_SENSE of the BTS7020 IS pins in ohm (Rev 0.6: R18/R20 = 1.8 kOhm). */
#ifndef DIMMER_IS_RSENSE_OHM
#define DIMMER_IS_RSENSE_OHM 1800u
#endif
/** @brief Typical current sense ratio kILIS of the BTS7020-2EPA. */
#define BTS_KILIS 3700u
/** @brief IS voltage from which a reading counts as saturated (fault or overcurrent), mV. */
#define IS_SATURATION_MV 3000u
/** @brief Supply divider VIN -> VINx_ADC (12 V -> about 1.09 V). */
#define VIN_DIVIDER 11u
/** @brief ADC reference (VREF+ = 3V3) in mV. */
#define ADC_VREF_MV 3300u
/** @brief "load" switches off automatically after this time. */
#define LOAD_TIMEOUT_MS 60000u

#define TX_SIZE 2048u /**< TX ring size, power of two. */
#define RX_SIZE 64u   /**< RX ring size, power of two. */

/** @brief Counters for the debugger and "stat". */
volatile uint32_t dimmer_debug_tx_dropped, dimmer_debug_rx_lost;
/* CAN runtime counters (can_runtime.c). */
extern volatile uint32_t dimmer_can_rx_dropped, dimmer_can_hw_lost, dimmer_can_bus_offs, dimmer_can_reply_mismatch;
/* Control task (dimmer_runtime.c). */
extern volatile uint32_t dimmer_control_cycles;
extern volatile store_result dimmer_storage_status;
extern volatile uint32_t dimmer_storage_saves;

static hal_uart_handle_t *uart;
static uint8_t tx_buf[TX_SIZE];
static volatile uint32_t tx_head, tx_tail, tx_busy; /* free-running indices; tx_busy = bytes in flight */
static uint8_t rx_byte, rx_buf[RX_SIZE];
static volatile uint32_t rx_head, rx_tail;
static volatile bool rx_armed;

static StaticTask_t console_tcb;
static StackType_t console_stack[768];

/** @brief Starts the next transmission if the UART is idle. Caller holds a critical section or runs in the ISR. */
static void kick(void) {
    if(tx_busy || tx_head==tx_tail) return;
    uint32_t start=tx_tail&(TX_SIZE-1u), len=tx_head-tx_tail;
    if(len>TX_SIZE-start) len=TX_SIZE-start; /* contiguous part; the rest follows */
    if(HAL_UART_Transmit_IT(uart,&tx_buf[start],len)==HAL_OK) tx_busy=len;
}
/** @brief Queues @p len bytes; drops all of them if they do not fit. */
static void put(const char *s, size_t len) {
    if(!uart || !len) return;
    taskENTER_CRITICAL();
    if(len>TX_SIZE-(tx_head-tx_tail)) dimmer_debug_tx_dropped++;
    else {
        for(size_t i=0;i<len;i++) tx_buf[(tx_head+i)&(TX_SIZE-1u)]=(uint8_t)s[i];
        tx_head+=(uint32_t)len;
        kick();
    }
    taskEXIT_CRITICAL();
}
/** @brief printf to the console (one line up to 191 characters, longer output is cut). */
static void out(const char *fmt, ...) __attribute__((format(printf,1,2)));
static void out(const char *fmt, ...) {
    char line[192];
    va_list ap;
    va_start(ap,fmt);
    int n=vsnprintf(line,sizeof line,fmt,ap);
    va_end(ap);
    if(n<0) return;
    put(line,(size_t)n<sizeof line ? (size_t)n : sizeof line-1u);
}

/** @brief HAL: TX part done, continue with the next part. */
void HAL_UART_TxCpltCallback(hal_uart_handle_t *h) {
    if(h!=uart) return;
    tx_tail+=tx_busy; tx_busy=0;
    kick();
}
/** @brief HAL: one byte received; store it and wait for the next. */
void HAL_UART_RxCpltCallback(hal_uart_handle_t *h, uint32_t size, hal_uart_rx_event_types_t event) {
    (void)event;
    if(h!=uart) return;
    if(size==1u) {
        if(rx_head-rx_tail<RX_SIZE) { rx_buf[rx_head&(RX_SIZE-1u)]=rx_byte; rx_head++; }
        else dimmer_debug_rx_lost++;
    }
    rx_armed=HAL_UART_Receive_IT(uart,&rx_byte,1)==HAL_OK;
}
/** @brief HAL: line error (overrun, framing, noise); the task re-arms reception. */
void HAL_UART_ErrorCallback(hal_uart_handle_t *h) {
    if(h!=uart) return;
    dimmer_debug_rx_lost++;
    rx_armed=false;
}
/** @brief USART2 interrupt (lowest priority). */
void USART2_IRQHandler(void) { if(uart) HAL_UART_IRQHandler(uart); }

/* ------------------------------------------------------------------ helpers */

/** @brief Milliseconds since scheduler start. */
static uint32_t now_ms(void) { return (uint32_t)(xTaskGetTickCount()*portTICK_PERIOD_MS); }
/** @brief Prints a level in 0.01 % as "12.34". */
static void pct_text(char *buf, size_t size, uint16_t level) { snprintf(buf,size,"%u.%02u",level/100u,level%100u); }
/** @brief Text for a store result. */
static const char *store_text(store_result r) {
    static const char *const t[]={"OK","EMPTY","CORRUPT","UNSUPPORTED","IO ERROR","NOT FOUND","INVALID","FULL","NOT READY"};
    return (unsigned)r<sizeof t/sizeof t[0] ? t[r] : "?";
}
/** @brief Text for a dimmer result. */
static const char *result_text(dimmer_result r) {
    static const char *const t[]={"OK","INVALID","LOCKED (fault)","NOT READY (outputs locked)","IO ERROR"};
    return (unsigned)r<sizeof t/sizeof t[0] ? t[r] : "?";
}
/** @brief Level of output pin @p pin of port @p p (ODR). */
static unsigned odr(const GPIO_TypeDef *p, unsigned pin) { return (p->ODR>>pin)&1u; }

/* ------------------------------------------------------------------ ADC */

static hal_adc_handle_t *adc;
static bool adc_ok;
/** @brief Index of the four regular ranks configured by Cube (mx_adc1.c). */
enum { AIN_VIN1, AIN_VIN2, AIN_IS_A, AIN_IS_B, AIN_COUNT };
static const char *const ain_name[AIN_COUNT]={"VIN1","VIN2","IS_A","IS_B"};

/** @brief Calibrates and enables ADC1 once. */
static void adc_start(void) {
    adc=mx_adc1_gethandle();
    if(!adc) return;
    bool calibrated=HAL_ADC_Calibrate(adc)==HAL_OK;
    adc_ok=HAL_ADC_Start(adc)==HAL_OK;
    if(!calibrated) out("ADC: calibration failed\r\n");
    if(!adc_ok) out("ADC: start failed\r\n");
}
/** @brief Converts the 4-rank sequence (VIN1, VIN2, IS_A, IS_B). @return false on timeout or if the ADC is not running. */
static bool adc_read(uint16_t raw[AIN_COUNT]) {
    if(!adc_ok) return false;
    bool ok=true;
    /* EOC per rank must be read before the next rank overwrites the data register. */
    vTaskSuspendAll();
    if(HAL_ADC_REG_StartConv(adc)!=HAL_OK) ok=false;
    for(unsigned i=0;ok && i<AIN_COUNT;i++) {
        if(HAL_ADC_REG_PollForConv(adc,5u)!=HAL_OK) ok=false;
        else raw[i]=(uint16_t)HAL_ADC_REG_ReadConversionData(adc);
    }
    (void)HAL_ADC_REG_StopConv(adc);
    (void)xTaskResumeAll();
    return ok;
}
/** @brief Raw 12-bit value to mV at the pin. */
static uint32_t to_mv(uint16_t raw) { return (uint32_t)raw*ADC_VREF_MV/4095u; }
/** @brief Load current in mA from the IS voltage (typical kILIS, R_SENSE). */
static uint32_t is_ma(uint32_t mv) { return mv*BTS_KILIS/DIMMER_IS_RSENSE_OHM; }

/* ------------------------------------------------------------------ output */

/** @brief Start banner: versions, reset cause, start address. */
static void banner(void) {
    uint32_t rsr=RCC->RSR;
    RCC->RSR|=RCC_RSR_RMVF; /* clear for the next reset */
    out("\r\n=== LED-Dimmer App " DIMMER_APP_VERSION_TEXT " (bootloader interface " DIMMER_BOOT_VERSION_TEXT ") ===\r\n");
    out("Reset:%s%s%s%s%s%s (RSR 0x%08lX)\r\n",
        rsr&RCC_RSR_BORRSTF ? " POR/BOR" : "", rsr&RCC_RSR_PINRSTF ? " PIN" : "",
        rsr&RCC_RSR_SFTRSTF ? " SOFTWARE" : "", rsr&RCC_RSR_IWDGRSTF ? " IWDG" : "",
        rsr&RCC_RSR_WWDGRSTF ? " WWDG" : "", rsr&RCC_RSR_LPWRRSTF ? " LOW-POWER" : "", (unsigned long)rsr);
    out("Start: %s (VTOR 0x%08lX), R_SENSE %u Ohm\r\n",
        SCB->VTOR==0x08012000u ? "via bootloader" : "direct (no bootloader)", (unsigned long)SCB->VTOR, DIMMER_IS_RSENSE_OHM);
    out("Outputs: ON is locked (bring-up, 'unlock <n>' per channel), OFF is real. 'help' lists commands.\r\n");
}
/** @brief Command list. */
static void help(void) {
    out("Commands (channel 1..4 as printed on the board):\r\n"
        "  stat            version, uptime, storage, CAN, channels\r\n"
        "  adc             raw ADC values VIN1/VIN2/IS_A/IS_B\r\n");
    out("  bts             BTS7020 pins (IN, DEN, DSEL) and IS\r\n"
        "  ch <n> <0..100> switch channel via the dimmer (0/off = off)\r\n"
        "  pwm <n> <0..100>, pwm off  PWM only (TIM8), BTS stays off\r\n");
    out("  diag <n>, diag off  DEN/DSEL for IS measurement of channel n\r\n"
        "  mon <ms>        status line every ms (100..10000, 0 = off)\r\n"
        "  log on|off      events (buttons, channels, storage, CAN)\r\n");
    out("  reset           restart\r\n");
    out("  ble [on|off|state]  BLE module: pins, release/hold reset, query state\r\n"
        "  load <n> <0..100> [mA], load off  load test: BTS ON + PWM, max. 60 s, trips above mA (default 1000)\r\n");
    out("  unlock <n> [mA]  real ON of channel n via the dimmer until reset, trips above mA (default 1000)\r\n");
}
/** @brief Channel states (one line per channel). */
static void channels(void) {
    dimmer_channel s[DIMMER_CHANNELS];
    dimmer_runtime_get_state(s);
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
        char lv[12],last[12],low[12];
        pct_text(lv,sizeof lv,s[i].level); pct_text(last,sizeof last,s[i].brightness); pct_text(low,sizeof low,s[i].low_light);
        out("  CH%u %-3s %s %% (LAST %s %%, low light %s %%) faults 0x%lX%s\r\n",i+1u,s[i].on ? "ON" : "OFF",
            lv,last,low,(unsigned long)s[i].faults,((dimmer_runtime_debug_unlocked()>>i)&1u) ? " UNLOCKED" : "");
    }
}
/** @brief "stat". */
static void stat(void) {
    uint32_t t=now_ms();
    out("App " DIMMER_APP_VERSION_TEXT ", uptime %lu.%03lu s, control cycles %lu\r\n",
        (unsigned long)(t/1000u),(unsigned long)(t%1000u),(unsigned long)dimmer_control_cycles);
    out("Storage: %s\r\n",store_text(dimmer_storage_status));
    out("CAN: %s, RX dropped %lu, HW lost %lu, bus-off %lu, reply mismatch %lu\r\n",
        can_runtime_error() ? "ERROR" : "ok",(unsigned long)dimmer_can_rx_dropped,(unsigned long)dimmer_can_hw_lost,
        (unsigned long)dimmer_can_bus_offs,(unsigned long)dimmer_can_reply_mismatch);
    out("Debug UART: TX dropped %lu, RX lost %lu\r\n",(unsigned long)dimmer_debug_tx_dropped,(unsigned long)dimmer_debug_rx_lost);
    channels();
}
/** @brief "adc". */
static void adc_cmd(void) {
    uint16_t raw[AIN_COUNT];
    if(!adc_read(raw)) { out("ADC: no reading (not started or timeout)\r\n"); return; }
    for(unsigned i=0;i<AIN_COUNT;i++) {
        uint32_t mv=to_mv(raw[i]);
        if(i<=AIN_VIN2) out("  %s raw %4u = %4lu mV at pin, supply approx. %lu.%02lu V\r\n",ain_name[i],raw[i],
            (unsigned long)mv,(unsigned long)(mv*VIN_DIVIDER/1000u),(unsigned long)(mv*VIN_DIVIDER%1000u/10u));
        else out("  %s raw %4u = %4lu mV, current approx. %lu mA%s\r\n",ain_name[i],raw[i],(unsigned long)mv,
            (unsigned long)is_ma(mv),mv>=IS_SATURATION_MV ? "  SATURATED (BTS fault/overcurrent?)" : "");
    }
}
/** @brief "bts": pin states of both BTS7020 and their IS readings. */
static void bts_cmd(void) {
    out("BTS A (Q1): IN0(CH2) %u IN1(CH1) %u DEN %u DSEL %u -> IS_A shows CH%u\r\n",odr(GPIOB,7),odr(GPIOB,8),odr(GPIOB,9),
        odr(GPIOD,2),odr(GPIOD,2) ? 1u : 2u);
    out("BTS B (Q2): IN0(CH4) %u IN1(CH3) %u DEN %u DSEL %u -> IS_B shows CH%u\r\n",odr(GPIOE,2),odr(GPIOC,13),odr(GPIOC,14),
        odr(GPIOC,15),odr(GPIOC,15) ? 3u : 4u);
    out("PWM TIM8: %s, CCR1..4 %lu %lu %lu %lu of %lu\r\n",(TIM8->BDTR&TIM_BDTR_MOE) ? "active" : "off",
        (unsigned long)TIM8->CCR1,(unsigned long)TIM8->CCR2,(unsigned long)TIM8->CCR3,(unsigned long)TIM8->CCR4,
        (unsigned long)(TIM8->ARR+1u));
    adc_cmd();
}
static void load_stop(const char *reason);

/** @brief Sets the TIM8 duty of channel @p ch (0..3) to @p pct percent and starts the timer. @return CCR value. */
static uint32_t pwm_set(int ch, uint32_t pct) {
    static const uint32_t enable[DIMMER_CHANNELS]={TIM_CCER_CC1E,TIM_CCER_CC2E,TIM_CCER_CC3E,TIM_CCER_CC4E};
    uint32_t value=(TIM8->ARR+1u)*pct/100u;
    taskENTER_CRITICAL();
    switch(ch) { case 0: TIM8->CCR1=value; break; case 1: TIM8->CCR2=value; break; case 2: TIM8->CCR3=value; break; default: TIM8->CCR4=value; break; }
    TIM8->CCER|=enable[ch];
    TIM8->BDTR|=TIM_BDTR_MOE;
    TIM8->CR1|=TIM_CR1_CEN;
    taskEXIT_CRITICAL();
    return value;
}
/** @brief "pwm": raw TIM8 duty for one channel, or all PWM off. BTS7020 inputs are not touched. */
static void pwm_cmd(int ch, uint32_t pct) {
    if(ch<0) {
        load_stop("pwm off");
        taskENTER_CRITICAL();
        TIM8->CCR1=0; TIM8->CCR2=0; TIM8->CCR3=0; TIM8->CCR4=0;
        TIM8->BDTR&=~TIM_BDTR_MOE; TIM8->CR1&=~TIM_CR1_CEN;
        taskEXIT_CRITICAL();
        out("PWM off\r\n");
        return;
    }
    uint32_t value=pwm_set(ch,pct);
    out("PWM CH%d = %lu %% (CCR %lu), BTS stays off\r\n",ch+1,(unsigned long)pct,(unsigned long)value);
}
/** @brief "diag": DEN/DSEL so that IS of the BTS shows channel @p ch; -1 switches DEN of both off. */
static void diag_cmd(int ch) {
    if(ch<0) {
        load_stop("diag off");
        GPIOB->BSRR=1u<<(9+16); GPIOC->BSRR=1u<<(14+16);
        out("DEN A/B off\r\n");
        return;
    }
    /* K1 = IN1_A (DSEL_A high), K2 = IN0_A (DSEL_A low), K3 = IN1_B (DSEL_B high), K4 = IN0_B (DSEL_B low). */
    bool high=(ch%2)==0;
    if(ch<2) { GPIOD->BSRR=high ? 1u<<2 : 1u<<(2+16); GPIOB->BSRR=1u<<9; }
    else { GPIOC->BSRR=high ? 1u<<15 : 1u<<(15+16); GPIOC->BSRR=1u<<14; }
    out("DEN %c on, DSEL %c = %u -> IS_%c shows CH%d\r\n",ch<2 ? 'A' : 'B',ch<2 ? 'A' : 'B',high ? 1u : 0u,ch<2 ? 'A' : 'B',ch+1);
}

/* ------------------------------------------------------------------ load test */

/** @brief BTS input pin of each channel: K1 IN1_A PB8, K2 IN0_A PB7, K3 IN1_B PC13, K4 IN0_B PE2. */
static GPIO_TypeDef *const in_port[DIMMER_CHANNELS]={GPIOB,GPIOB,GPIOC,GPIOE};
static const unsigned in_pin[DIMMER_CHANNELS]={8u,7u,13u,2u};
static int load_ch=-1;          /* channel under test, -1 = none */
static uint32_t load_limit_ma, load_start, load_peak_mv;

/** @brief Ends a running load test (IN low, duty 0, DEN low) and prints @p reason. */
static void load_stop(const char *reason) {
    if(load_ch<0) return;
    int ch=load_ch;
    load_ch=-1;
    in_port[ch]->BSRR=1u<<(in_pin[ch]+16u);
    (void)pwm_set(ch,0u);
    if(ch<2) GPIOB->BSRR=1u<<(9+16); else GPIOC->BSRR=1u<<(14+16);
    uint32_t t=now_ms()-load_start;
    out("Load test CH%d ended: %s (after %lu.%lu s, IS max. %lu mV = approx. %lu mA)\r\n",ch+1,reason,
        (unsigned long)(t/1000u),(unsigned long)(t%1000u/100u),(unsigned long)load_peak_mv,(unsigned long)is_ma(load_peak_mv));
}
/** @brief "load": switch channel @p ch on with @p pct duty, switch off above @p limit_ma; ch -1 = off. */
static void load_cmd(int ch, uint32_t pct, uint32_t limit_ma) {
    if(ch<0) {
        if(load_ch<0) out("No load test active\r\n"); else load_stop("load off");
        return;
    }
    if(!adc_ok) { out("Load test not possible: ADC not running (no monitoring)\r\n"); return; }
    if(dimmer_runtime_debug_unlocked()&(3u<<(ch&~1))) { out("Load test not possible: a channel of this BTS is unlocked\r\n"); return; }
    load_stop("new load test");
    bool high=(ch%2)==0; /* DSEL: K1/K3 high, K2/K4 low */
    (void)pwm_set(ch,pct);
    if(ch<2) { GPIOD->BSRR=high ? 1u<<2 : 1u<<(2+16); GPIOB->BSRR=1u<<9; }
    else { GPIOC->BSRR=high ? 1u<<15 : 1u<<(15+16); GPIOC->BSRR=1u<<14; }
    load_ch=ch; load_limit_ma=limit_ma; load_start=now_ms(); load_peak_mv=0;
    in_port[ch]->BSRR=1u<<in_pin[ch];
    out("Load test CH%d: BTS ON, PWM %lu %%, trips above %lu mA or IS >= %u mV, max. %u s. 'load off' ends it.\r\n",
        ch+1,(unsigned long)pct,(unsigned long)limit_ma,IS_SATURATION_MV,LOAD_TIMEOUT_MS/1000u);
}
/** @brief Supervises a running load test (every console cycle). */
static void load_poll(void) {
    if(load_ch<0) return;
    if(!((in_port[load_ch]->ODR>>in_pin[load_ch])&1u)) { load_stop("OFF command from dimmer"); return; }
    if((uint32_t)(now_ms()-load_start)>=LOAD_TIMEOUT_MS) { load_stop("time limit reached"); return; }
    uint16_t raw[AIN_COUNT];
    if(!adc_read(raw)) { load_stop("ADC error"); return; }
    uint32_t mv=to_mv(raw[load_ch<2 ? AIN_IS_A : AIN_IS_B]);
    if(mv>load_peak_mv) load_peak_mv=mv;
    if(mv>=IS_SATURATION_MV) load_stop("TRIPPED, IS saturated (BTS fault/overcurrent)");
    else if(is_ma(mv)>load_limit_ma) load_stop("TRIPPED, current above limit");
}

/* ------------------------------------------------------------------ unlock */

/** @brief After switch-on, readings above the limit are ignored this long (LED driver inrush), ms. */
#define UNLOCK_BLANK_MS 30u

static uint32_t unlock_limit_ma[DIMMER_CHANNELS], unlock_peak_mv[DIMMER_CHANNELS], unlock_on_since[DIMMER_CHANNELS];
static bool unlock_was_on[DIMMER_CHANNELS];
static uint32_t request_id=0x44000000u; /* "D...": debug requests, own reply queue */

/** @brief "unlock": lift the bring-up guard of channel @p ch until reset, trip above @p limit_ma. */
static void unlock_cmd(int ch, uint32_t limit_ma) {
    uint32_t mask=dimmer_runtime_debug_unlocked();
    if(!adc_ok) { out("Unlock not possible: ADC not running (no monitoring)\r\n"); return; }
    if((mask>>(ch^1))&1u) { out("Unlock not possible: CH%d of the same BTS is unlocked (one IS reading per BTS)\r\n",(ch^1)+1); return; }
    if(load_ch>=0 && load_ch/2==ch/2) load_stop("unlock");
    unlock_limit_ma[ch]=limit_ma; unlock_peak_mv[ch]=0;
    (void)dimmer_runtime_debug_unlock((unsigned)ch);
    out("CH%d unlocked until reset: ON via buttons/ch/CAN is real, trips above %lu mA or IS >= %u mV.\r\n",
        ch+1,(unsigned long)limit_ma,IS_SATURATION_MV);
    /* Clear a latched fault (e.g. an earlier trip); only possible while the channel is OFF. */
    dimmer_command cmd={DIMMER_CMD_RESET_FAULT,++request_id,(unsigned)ch,false,0,0,false};
    if(!dimmer_runtime_debug_submit(&cmd)) out("CH%d: queue full, fault not cleared\r\n",ch+1);
    out("  Fault of CH%d is cleared if it is OFF. A pending restore switches it on within 100 ms.\r\n",ch+1);
}
/** @brief Supervises unlocked channels that are ON (every console cycle). */
static void unlock_poll(void) {
    uint32_t mask=dimmer_runtime_debug_unlocked();
    for(int ch=0; mask && ch<(int)DIMMER_CHANNELS; ch++) {
        bool on=((mask>>ch)&1u) && ((in_port[ch]->ODR>>in_pin[ch])&1u);
        if(on && !unlock_was_on[ch]) unlock_on_since[ch]=now_ms();
        unlock_was_on[ch]=on;
        if(!on) continue;
        bool blank=(uint32_t)(now_ms()-unlock_on_since[ch])<UNLOCK_BLANK_MS;
        uint16_t raw[AIN_COUNT];
        uint32_t mv=0, fault=DIMMER_FAULT_OVERCURRENT;
        const char *why=NULL;
        if(!adc_read(raw)) { why="ADC error"; fault=DIMMER_FAULT_DRIVER; }
        else {
            mv=to_mv(raw[ch<2 ? AIN_IS_A : AIN_IS_B]);
            if(mv>unlock_peak_mv[ch]) unlock_peak_mv[ch]=mv;
            if(blank) continue; /* inrush after switch-on; the BTS7020 limits the current itself */
            if(mv>=IS_SATURATION_MV) { why="IS saturated (BTS fault/overcurrent)"; fault|=DIMMER_FAULT_DRIVER; }
            else if(is_ma(mv)>unlock_limit_ma[ch]) why="current above limit";
        }
        if(!why) continue;
        in_port[ch]->BSRR=1u<<(in_pin[ch]+16u); /* off at once; the dimmer latches the fault next cycle */
        dimmer_runtime_trip((unsigned)ch,fault);
        out("CH%d TRIPPED: %s, IS %lu mV = approx. %lu mA (peak %lu mV). Fault latched, 'unlock %d' clears it.\r\n",
            ch+1,why,(unsigned long)mv,(unsigned long)is_ma(mv),(unsigned long)unlock_peak_mv[ch],ch+1);
    }
}

/* ------------------------------------------------------------------ BLE (Proteus IV on USART1) */

/** @brief Level of input pin @p pin of port @p p (IDR). */
static unsigned idr(const GPIO_TypeDef *p, unsigned pin) { return (p->IDR>>pin)&1u; }
/** @brief Discards received bytes and clears USART1 error flags. */
static void ble_flush(void) {
    USART1->ICR=USART_ICR_ORECF|USART_ICR_FECF|USART_ICR_NECF|USART_ICR_PECF;
    for(unsigned i=0;i<64u && (USART1->ISR&USART_ISR_RXNE_RXFNE);i++) (void)USART1->RDR;
}
/** @brief Receives bytes from the module for @p ms and prints them as hex. Hardware RTS throttles the module. */
static unsigned ble_receive(uint8_t *buf, unsigned size, uint32_t ms) {
    unsigned n=0;
    uint32_t start=now_ms(), polled=start;
    while((uint32_t)(now_ms()-start)<ms) {
        if((uint32_t)(now_ms()-polled)>=10u) { polled=now_ms(); load_poll(); unlock_poll(); } /* keep outputs supervised */
        uint32_t isr=USART1->ISR;
        if(isr&(USART_ISR_ORE|USART_ISR_FE|USART_ISR_NE)) USART1->ICR=USART_ICR_ORECF|USART_ICR_FECF|USART_ICR_NECF;
        if(isr&USART_ISR_RXNE_RXFNE) { uint8_t b=(uint8_t)USART1->RDR; if(n<size) buf[n++]=b; }
        else taskYIELD();
    }
    return n;
}
/** @brief Prints @p n bytes as hex and decodes known Proteus frames. */
static void ble_print(const uint8_t *b, unsigned n) {
    if(!n) { out("  no response\r\n"); return; }
    char line[3*32+1]; unsigned len=0;
    for(unsigned i=0;i<n && i<32u;i++) len+=(unsigned)snprintf(&line[len],sizeof line-len,"%02X ",b[i]);
    out("  %u Bytes: %s%s\r\n",n,line,n>32u ? "..." : "");
    for(unsigned i=0;i+4u<n;i++) {
        if(b[i]!=0x02u) continue;
        unsigned plen=b[i+2]|(unsigned)b[i+3]<<8, end=i+4u+plen;
        if(end>=n) continue;
        uint8_t cs=0; for(unsigned k=i;k<end;k++) cs^=b[k];
        const char *ok=cs==b[end] ? "" : " (bad checksum)";
        if(b[i+1]==0x81u && plen>=1u) out("  STARTUP_IND, mode 0x%02X%s\r\n",b[i+4],ok);
        else if(b[i+1]==0x41u && plen>=3u) out("  GETSTATE_CNF: status 0x%02X, mode 0x%02X, info 0x%02X%s\r\n",b[i+4],b[i+5],b[i+6],ok);
        else out("  frame CMD 0x%02X, length %u%s\r\n",b[i+1],plen,ok);
        i=end;
    }
}
/** @brief "ble": status, reset release (on), reset hold (off), CMD_GETSTATE_REQ (state). */
static void ble_cmd(uint32_t sub) {
    uint8_t buf[64];
    if(sub==DEBUG_BLE_OFF) {
        GPIOA->BSRR=1u<<(15+16); GPIOC->BSRR=1u<<10; /* /RESET low, UART_ENABLE high (off) */
        out("BLE: module held in reset, UART off\r\n");
        return;
    }
    if(sub==DEBUG_BLE_ON) {
        USART1->CR1|=USART_CR1_TE|USART_CR1_RE|USART_CR1_UE;
        GPIOA->BSRR=1u<<(15+16);
        GPIOC->BSRR=1u<<(11+16); GPIOC->BSRR=1u<<(12+16); /* MODE_0/1 low: command mode */
        GPIOC->BSRR=1u<<(10+16);                          /* UART_ENABLE low: on */
        vTaskDelay(pdMS_TO_TICKS(10));
        ble_flush();
        GPIOA->BSRR=1u<<15;                               /* release /RESET: module starts */
        out("BLE: reset released, waiting 1 s for startup message\r\n");
        ble_print(buf,ble_receive(buf,sizeof buf,1000u));
        out("  D16 (LED_0) should blink now (advertising, 1 s on/off), name in nRF Connect e.g. \"Proteus-IV\"\r\n");
        return;
    }
    if(sub==DEBUG_BLE_STATE) {
        static const uint8_t req[]={0x02u,0x01u,0x00u,0x00u,0x03u}; /* CMD_GETSTATE_REQ */
        if(!odr(GPIOA,15) || odr(GPIOC,10)) { out("BLE: module is in reset or UART off, run 'ble on' first\r\n"); return; }
        ble_flush();
        for(unsigned i=0;i<sizeof req;i++) {
            uint32_t start=now_ms();
            load_poll(); unlock_poll();
            while(!(USART1->ISR&USART_ISR_TXE_TXFNF)) {
                if((uint32_t)(now_ms()-start)>100u) { out("BLE: send blocked (CTS from module missing?)\r\n"); return; }
                taskYIELD();
            }
            USART1->TDR=req[i];
        }
        out("BLE: GETSTATE_REQ sent\r\n");
        ble_print(buf,ble_receive(buf,sizeof buf,300u));
        return;
    }
    out("BLE: /RESET (PA15) %u, UART_EN (PC10, 0 = on) %u, MODE_0 %u, MODE_1 %u\r\n",
        odr(GPIOA,15),odr(GPIOC,10),odr(GPIOC,11),odr(GPIOC,12));
    out("     LED_0 (PC6) %u, LED_1 (PC7) %u, CTS input (PA11) %u, RTS output (PA12) %u, USART1 CR1 0x%08lX\r\n",
        idr(GPIOC,6),idr(GPIOC,7),idr(GPIOA,11),idr(GPIOA,12),(unsigned long)USART1->CR1);
}

/* ------------------------------------------------------------------ task */

static uint32_t monitor_ms, monitor_last;
static bool log_on=true;

/** @brief Executes one input line. */
static void execute(const char *line) {
    debug_cmd c;
    (void)debug_cmd_parse(line,&c);
    switch(c.kind) {
    case DEBUG_CMD_EMPTY: break;
    case DEBUG_CMD_HELP: help(); break;
    case DEBUG_CMD_STAT: stat(); break;
    case DEBUG_CMD_ADC: adc_cmd(); break;
    case DEBUG_CMD_BTS: bts_cmd(); break;
    case DEBUG_CMD_PWM: pwm_cmd(c.channel,c.value); break;
    case DEBUG_CMD_DIAG: diag_cmd(c.channel); break;
    case DEBUG_CMD_MON: monitor_ms=c.value; monitor_last=now_ms(); out("Monitor %s\r\n",c.value ? "on" : "off"); break;
    case DEBUG_CMD_LOG: log_on=c.value!=0u; out("Events %s\r\n",log_on ? "on" : "off"); break;
    case DEBUG_CMD_BLE: ble_cmd(c.value); break;
    case DEBUG_CMD_LOAD: load_cmd(c.channel,c.value,c.limit); break;
    case DEBUG_CMD_UNLOCK: unlock_cmd(c.channel,c.limit); break;
    case DEBUG_CMD_CH: {
        dimmer_command cmd={DIMMER_CMD_SET,++request_id,(unsigned)c.channel,c.value>0u,(uint16_t)(c.value*100u),0,false};
        if(dimmer_runtime_debug_submit(&cmd)) out("CH%d: command sent (%lu %%)\r\n",c.channel+1,(unsigned long)c.value);
        else out("CH%d: queue full\r\n",c.channel+1);
        break;
    }
    case DEBUG_CMD_RESET: {
        load_stop("reset");
        out("Restarting...\r\n");
        for(unsigned i=0;i<20u && tx_head!=tx_tail;i++) vTaskDelay(pdMS_TO_TICKS(5));
        NVIC_SystemReset();
        break;
    }
    case DEBUG_CMD_UNKNOWN: out("Unknown command, 'help' lists all\r\n"); break;
    case DEBUG_CMD_BAD_ARGS: out("Bad arguments, 'help' lists all\r\n"); break;
    }
}

/** @brief Line input (echo, backspace, history with arrow up/down, see debug_line_feed()); executes complete lines. */
static void input(void) {
    static debug_line editor={.browse=-1};
    static char cmd[DEBUG_CMD_MAX_LINE+1u], echo[DEBUG_LINE_ECHO_MAX];
    while(rx_tail!=rx_head) {
        char ch=(char)rx_buf[rx_tail&(RX_SIZE-1u)];
        rx_tail++;
        unsigned n;
        debug_line_event e=debug_line_feed(&editor,ch,cmd,echo,&n);
        if(n) put(echo,n);
        if(e==DEBUG_LINE_TOO_LONG) out("Line too long (max. %u characters)\r\n",DEBUG_CMD_MAX_LINE);
        else if(e==DEBUG_LINE_READY) execute(cmd);
    }
}

/** @brief Logs button edges, channel changes, storage and CAN state changes. */
static void events(void) {
    static uint8_t buttons;
    static dimmer_channel last[DIMMER_CHANNELS];
    static store_result storage=STORE_NOT_READY;
    static uint32_t saves;
    static bool can_error, first=true;
    uint32_t t=now_ms();
    uint8_t mask=(uint8_t)((~GPIOA->IDR>>4)&15u);
    dimmer_channel s[DIMMER_CHANNELS];
    dimmer_runtime_get_state(s);
    /* Read as a pair (written together by the control task), so one save gives exactly one line. */
    taskENTER_CRITICAL();
    uint32_t sv=dimmer_storage_saves;
    store_result st=dimmer_storage_status;
    taskEXIT_CRITICAL();
    bool ce=can_runtime_error();
    if(first) { memcpy(last,s,sizeof last); buttons=mask; saves=sv; first=false; can_error=!ce; }
    if(!log_on) { memcpy(last,s,sizeof last); buttons=mask; storage=st; saves=sv; can_error=ce; return; }
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
        if((mask^buttons)&(1u<<i)) out("[%lu.%03lu] Button %u %s\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u),
            i+1u,(mask&(1u<<i)) ? "pressed" : "released");
        if(s[i].on!=last[i].on || s[i].level!=last[i].level || s[i].brightness!=last[i].brightness ||
           s[i].low_light!=last[i].low_light || s[i].boot_max!=last[i].boot_max || s[i].faults!=last[i].faults) {
            char lv[12],lastv[12],low[12];
            pct_text(lv,sizeof lv,s[i].level); pct_text(lastv,sizeof lastv,s[i].brightness); pct_text(low,sizeof low,s[i].low_light);
            out("[%lu.%03lu] CH%u %s %s %% (LAST %s %%, low light %s %%, start %s) faults 0x%lX\r\n",
                (unsigned long)(t/1000u),(unsigned long)(t%1000u),i+1u,s[i].on ? "ON" : "OFF",lv,lastv,low,
                s[i].boot_max ? "MAX" : "LAST",(unsigned long)s[i].faults);
        }
    }
    if(sv!=saves) {
        if(st==STORE_OK) out("[%lu.%03lu] Storage: saved (OK)\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u));
        else out("[%lu.%03lu] Storage: save failed (%s)\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u),store_text(st));
    } else if(st!=storage) out("[%lu.%03lu] Storage: %s\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u),store_text(st));
    if(ce!=can_error) out("[%lu.%03lu] CAN: %s\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u),ce ? "ERROR" : "ok");
    /* Take over the save count too, otherwise one completion would be logged every cycle. */
    memcpy(last,s,sizeof last); buttons=mask; storage=st; saves=sv; can_error=ce;
}

/** @brief Periodic one-line status ("mon"). */
static void monitor(void) {
    uint16_t raw[AIN_COUNT];
    uint32_t t=now_ms();
    dimmer_channel s[DIMMER_CHANNELS];
    dimmer_runtime_get_state(s);
    if(!adc_read(raw)) { out("[%lu.%03lu] ADC Timeout\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u)); return; }
    uint32_t v1=to_mv(raw[AIN_VIN1])*VIN_DIVIDER, v2=to_mv(raw[AIN_VIN2])*VIN_DIVIDER;
    uint32_t a=to_mv(raw[AIN_IS_A]), b=to_mv(raw[AIN_IS_B]);
    out("[%lu.%03lu] VIN1 %lu.%02lu V VIN2 %lu.%02lu V IS_A %lu mV%s IS_B %lu mV%s CH:%c%c%c%c\r\n",
        (unsigned long)(t/1000u),(unsigned long)(t%1000u),(unsigned long)(v1/1000u),(unsigned long)(v1%1000u/10u),
        (unsigned long)(v2/1000u),(unsigned long)(v2%1000u/10u),(unsigned long)a,a>=IS_SATURATION_MV ? "!" : "",
        (unsigned long)b,b>=IS_SATURATION_MV ? "!" : "",
        s[0].on ? '1' : '-',s[1].on ? '2' : '-',s[2].on ? '3' : '-',s[3].on ? '4' : '-');
}

/** @brief Console task: banner, then input, replies, events and monitor every 10 ms. */
static void console_task(void *arg) {
    (void)arg;
    banner();
    adc_start();
    rx_armed=HAL_UART_Receive_IT(uart,&rx_byte,1)==HAL_OK;
    for(;;) {
        if(!rx_armed) {
            taskENTER_CRITICAL();
            hal_status_t s=HAL_UART_Receive_IT(uart,&rx_byte,1);
            rx_armed=s==HAL_OK || s==HAL_BUSY; /* BUSY: reception still active after the error */
            taskEXIT_CRITICAL();
        }
        input();
        dimmer_reply r;
        while(dimmer_runtime_debug_reply(&r)) out("CH%u: %s\r\n",r.channel+1u,result_text(r.result));
        load_poll();
        unlock_poll();
        events();
        if(monitor_ms && (uint32_t)(now_ms()-monitor_last)>=monitor_ms) { monitor_last=now_ms(); monitor(); }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

bool debug_console_start(void) {
    uart=mx_usart2_uart_gethandle();
    if(!uart) return false;
    NVIC_SetPriority(USART2_IRQn,configLIBRARY_LOWEST_INTERRUPT_PRIORITY);
    NVIC_EnableIRQ(USART2_IRQn);
    return xTaskCreateStatic(console_task,"DebugUart",sizeof console_stack/sizeof console_stack[0],NULL,1,
                             console_stack,&console_tcb)!=NULL;
}
#endif
