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
 * ADC1 belongs to output_stage.c (current measurement); the console reads it through
 * output_stage_adc_read() (one sequence at a time, scheduler suspended).
 *
 * Bench helpers for the first boards (debug builds only):
 * - "ble": shows the state of the BLE driver (ble_runtime.c owns USART1 and the module),
 *   "ble reset" restarts the module.
 * - "load": switches one channel really on (BTS IN + DEN, TIM8 duty) for at most
 *   LOAD_TIMEOUT_MS, supervised every console cycle (10 ms) by the IS reading. It
 *   bypasses the dimmer controller and claims the BTS from the measurement task
 *   (output_stage_debug_claim()); any OFF of the dimmer for that channel ends it.
 * - "unlock": releases the output stage of one channel until the next reset (bring-up
 *   lock), optionally with a new trip current. Measurement and protection run in
 *   output_stage.c, independent of the console.
 * - "trace": records the IS reading of one channel as fast as the ADC allows (or at a
 *   fixed interval) into a static buffer, then prints it as CSV for tools/plot_trace.py.
 *   Sampling runs in this task with the scheduler suspended only for one conversion
 *   sequence at a time. The BTS is claimed for the recording; a load test or a dimmer
 *   ON of the traced channel is checked on every sample.
 */
#include "debug_console.h"
#if defined(DIMMER_DEBUG_UART) && DIMMER_DEBUG_UART
#include "debug_cmd.h"
#include "dimmer_runtime.h"
#include "dimmer_version.h"
#include "can_runtime.h"
#include "ble_runtime.h"
#include "factory_reset.h"
#include "storage_service.h"
#include "settings_store.h"
#include "mx_usart2.h"
#include "output_stage.h"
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
/** @brief Typical current sense ratio kILIS of the BTS7020-2EPA (trace header). */
#define BTS_KILIS 3700u
/** @brief IS voltage from which a reading counts as saturated (fault or overcurrent), mV. */
#define IS_SATURATION_MV OUTPUT_IS_SATURATION_MV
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

/* ADC1 belongs to output_stage.c; the console only reads it (one sequence at a time). */
enum { AIN_VIN1=OUTPUT_AIN_VIN1, AIN_VIN2=OUTPUT_AIN_VIN2, AIN_IS_A=OUTPUT_AIN_IS_A, AIN_IS_B=OUTPUT_AIN_IS_B, AIN_COUNT=OUTPUT_AIN_COUNT };
static const char *const ain_name[AIN_COUNT]={"VIN1","VIN2","IS_A","IS_B"};
/** @brief Converts the first @p ranks ranks of the sequence (VIN1, VIN2, IS_A, IS_B). */
static bool adc_read_ranks(uint16_t raw[AIN_COUNT], unsigned ranks) { return output_stage_adc_read(raw,ranks); }
/** @brief Converts the 4-rank sequence. @return false on timeout or if the ADC is not running. */
static bool adc_read(uint16_t raw[AIN_COUNT]) { return adc_read_ranks(raw,AIN_COUNT); }
/** @brief true if the ADC delivers readings. */
static bool adc_running(void) { uint16_t raw[AIN_COUNT]; return adc_read_ranks(raw,1u); }
/** @brief Raw 12-bit value to mV at the pin. */
static uint32_t to_mv(uint16_t raw) { return output_stage_mv(raw); }
/** @brief Load current in mA from the IS voltage (typical kILIS, R_SENSE). */
static uint32_t is_ma(uint32_t mv) { return output_stage_is_ma(mv); }
/** @brief Supply voltage in mV from the VINx_ADC pin voltage. */
static uint32_t vin_mv(uint32_t mv) { return output_stage_vin_mv(mv); }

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
    if(output_stage_has_lock()) out("Outputs: bring-up lock, ON needs 'unlock <n>' (or BLE UNLOCK) per channel, OFF is real. 'help' lists commands.\r\n");
    else out("Outputs: released (no bring-up lock), trip current %u mA per channel. 'help' lists commands.\r\n",output_stage_trip(0));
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
    out("  ble [reset|unbond]  BLE driver state and counters, restart the module, delete all bonds\r\n"
        "  ble secflags <0..9>  Proteus RF_SecFlags, stored (0 = no pairing, 5 = PIN, factory)\r\n");
    out("  ble pin <6 digits>  new pairing PIN, stored, deletes all bonds\r\n"
        "  factory reset a|b|c  a: all but trip current/enabled, b: name/NMEA/BLE, c: everything\r\n");
    out("  load <n> <0..100> [mA], load off  load test: BTS ON + PWM, max. 60 s, trips above mA (default 1000)\r\n");
    out("  freq <200..2000>  PWM frequency in Hz (all channels), not stored (1000 after a start)\r\n"
        "  curve <n> cie|lin|switch  function of channel n: dimming (CIE 1931 or linear) or on/off, stored\r\n"
        "  hwtrip            hardware trip current: highest channel trip + 1 A (2500..9500, Rev 0.6 DAC)\r\n");
    out("  start last|off    after a start: channels as before (LAST) or all off, stored\r\n"
        "  name <n> [text]   name of channel n, up to 10 characters (none = delete), stored\r\n");
    out("  dsel <n>|auto     hold DSEL of the BTS on channel n (test; other channel unsupervised)\r\n");
    out("  unlock <n> [mA]  release channel n until reset (bring-up lock), optional new trip current in mA\r\n");
    out("  trace <n> [ms] [us]  record IS of channel n for ms (1..1000, default 10) every us (0 = fastest), print CSV\r\n");
}
/** @brief Channel states (one line per channel). */
static void channels(void) {
    dimmer_channel s[DIMMER_CHANNELS];
    dimmer_runtime_get_state(s);
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
        char lv[12],last[12],low[12];
        pct_text(lv,sizeof lv,s[i].level); pct_text(last,sizeof last,s[i].brightness); pct_text(low,sizeof low,s[i].low_light);
        output_current c; output_stage_current(i,&c);
        char cur[32];
        if(c.valid) snprintf(cur,sizeof cur,"%u mA (peak %u)",c.mean_ma,c.peak_ma); else snprintf(cur,sizeof cur,"- mA");
        out("  CH%u %-3s %s %% (LAST %s %%, low light %s %%) faults 0x%lX, %s, trip %u mA%s%s\r\n",i+1u,s[i].on ? "ON" : "OFF",
            lv,last,low,(unsigned long)s[i].faults,cur,output_stage_trip(i),
            ((output_stage_released()>>i)&1u) ? " RELEASED" : "",((output_stage_enabled()>>i)&1u) ? "" : " DISABLED");
    }
}
/** @brief "stat". */
static void stat(void) {
    uint32_t t=now_ms();
    out("App " DIMMER_APP_VERSION_TEXT ", uptime %lu.%03lu s, control cycles %lu\r\n",
        (unsigned long)(t/1000u),(unsigned long)(t%1000u),(unsigned long)dimmer_control_cycles);
    out("Storage: %s\r\n",store_text(dimmer_storage_status));
    {
        output_config oc; dimmer_runtime_output_config(&oc);
        const char *f[DIMMER_CHANNELS];
        for(unsigned i=0;i<DIMMER_CHANNELS;i++) f[i]=((oc.on_off>>i)&1u) ? "ON/OFF" : ((oc.linear>>i)&1u) ? "LIN" : "CIE";
        out("PWM: %u Hz, function CH1..CH4: %s %s %s %s, HW trip %u mA, start %s\r\n",output_stage_pwm_hz(),f[0],f[1],f[2],f[3],
            output_config_hw_trip(&oc),oc.start_off ? "OFF" : "LAST");
        out("Names CH1..CH4: \"%s\" \"%s\" \"%s\" \"%s\"\r\n",oc.names[0],oc.names[1],oc.names[2],oc.names[3]);
    }
    out("CAN: %s, RX dropped %lu, HW lost %lu, bus-off %lu, reply mismatch %lu\r\n",
        can_runtime_error() ? "ERROR" : "ok",(unsigned long)dimmer_can_rx_dropped,(unsigned long)dimmer_can_hw_lost,
        (unsigned long)dimmer_can_bus_offs,(unsigned long)dimmer_can_reply_mismatch);
    {
        static const char *const bus_text[]={"error active","error passive","BUS-OFF"};
        uint8_t tec,rec,bs=can_runtime_bus_state(&tec,&rec);
        out("CAN controller: %s, TEC %u, REC %u%s\r\n",bus_text[bs],tec,rec,
            bs==1u && rec<128u ? " (no ACK from other nodes?)" : "");
    }
    out("Debug UART: TX dropped %lu, RX lost %lu, ADC overruns repeated %lu\r\n",(unsigned long)dimmer_debug_tx_dropped,
        (unsigned long)dimmer_debug_rx_lost,(unsigned long)output_stage_adc_overruns());
    channels();
}
/** @brief "adc". */
static void adc_cmd(void) {
    uint16_t raw[AIN_COUNT];
    if(!adc_read(raw)) { out("ADC: no reading (not started or timeout)\r\n"); return; }
    for(unsigned i=0;i<AIN_COUNT;i++) {
        uint32_t mv=to_mv(raw[i]);
        if(i<=AIN_VIN2) out("  %s raw %4u = %4lu mV at pin, supply approx. %lu.%02lu V\r\n",ain_name[i],raw[i],
            (unsigned long)mv,(unsigned long)(vin_mv(mv)/1000u),(unsigned long)(vin_mv(mv)%1000u/10u));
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
    out("PWM TIM8: %s, on-time CH1..4 %lu %lu %lu %lu of %lu\r\n",(TIM8->BDTR&TIM_BDTR_MOE) ? "active" : "off",
        (unsigned long)output_stage_pwm_on(0),(unsigned long)output_stage_pwm_on(1),(unsigned long)output_stage_pwm_on(2),(unsigned long)output_stage_pwm_on(3),
        (unsigned long)(TIM8->ARR+1u));
    adc_cmd();
}
static void load_stop(const char *reason);

/** @brief Sets the TIM8 duty of channel @p ch (0..3) to @p pct percent and starts the timer. @return On-time in timer counts. */
static uint32_t pwm_set(int ch, uint32_t pct) {
    static const uint32_t enable[DIMMER_CHANNELS]={TIM_CCER_CC1E,TIM_CCER_CC2E,TIM_CCER_CC3E,TIM_CCER_CC4E};
    uint32_t value=(TIM8->ARR+1u)*pct/100u;
    taskENTER_CRITICAL();
    output_stage_pwm_write((unsigned)ch,value);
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
        for(unsigned k=0;k<DIMMER_CHANNELS;k++) output_stage_pwm_write(k,0);
        TIM8->BDTR&=~TIM_BDTR_MOE; TIM8->CR1&=~TIM_CR1_CEN;
        taskEXIT_CRITICAL();
        out("PWM off\r\n");
        return;
    }
    uint32_t value=pwm_set(ch,pct);
    out("PWM CH%d = %lu %% (on %lu counts), BTS stays off\r\n",ch+1,(unsigned long)pct,(unsigned long)value);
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
    output_stage_debug_claim((unsigned)ch/2u,false);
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
    if(!adc_running()) { out("Load test not possible: ADC not running (no monitoring)\r\n"); return; }
    if(((in_port[ch&~1]->ODR>>in_pin[ch&~1])&1u) || ((in_port[ch|1]->ODR>>in_pin[ch|1])&1u)) {
        out("Load test not possible: a channel of this BTS is on (dimmer)\r\n"); return;
    }
    load_stop("new load test");
    output_stage_debug_claim((unsigned)ch/2u,true); /* the measurement task leaves DSEL of this BTS alone */
    bool high=(ch%2)==0; /* DSEL: K1/K3 high, K2/K4 low */
    (void)pwm_set(ch,pct);
    if(ch<2) { GPIOD->BSRR=high ? 1u<<2 : 1u<<(2+16); GPIOB->BSRR=1u<<9; }
    else { GPIOC->BSRR=high ? 1u<<15 : 1u<<(15+16); GPIOC->BSRR=1u<<14; }
    load_ch=ch; load_limit_ma=limit_ma; load_start=now_ms(); load_peak_mv=0;
    in_port[ch]->BSRR=1u<<in_pin[ch];
    out("Load test CH%d: BTS ON, PWM %lu %%, trips above %lu mA or IS >= %u mV, max. %u s. 'load off' ends it.\r\n",
        ch+1,(unsigned long)pct,(unsigned long)limit_ma,IS_SATURATION_MV,LOAD_TIMEOUT_MS/1000u);
}
/** @brief Checks a running load test with one IS reading of its channel (@p ok false: ADC error). */
static void load_check(bool ok, uint32_t mv) {
    if(load_ch<0) return;
    if(!((in_port[load_ch]->ODR>>in_pin[load_ch])&1u)) { load_stop("OFF command from dimmer"); return; }
    if((uint32_t)(now_ms()-load_start)>=LOAD_TIMEOUT_MS) { load_stop("time limit reached"); return; }
    if(!ok) { load_stop("ADC error"); return; }
    if(mv>load_peak_mv) load_peak_mv=mv;
    if(mv>=IS_SATURATION_MV) load_stop("TRIPPED, IS saturated (BTS fault/overcurrent)");
    else if(is_ma(mv)>load_limit_ma) load_stop("TRIPPED, current above limit");
}
/** @brief Supervises a running load test (every console cycle). */
static void load_poll(void) {
    if(load_ch<0) return;
    uint16_t raw[AIN_COUNT];
    bool ok=adc_read(raw);
    load_check(ok,ok ? to_mv(raw[load_ch<2 ? AIN_IS_A : AIN_IS_B]) : 0u);
}

/* ------------------------------------------------------------------ unlock */

static uint32_t request_id=0x44000000u; /* "D...": debug requests, own reply queue */
static uint32_t all_channels_request; /* request id of the last command for all channels (freq, start) */

/** @brief "freq": PWM frequency of all channels through the control task (like BLE SET_PWM, not stored). */
static void freq_cmd(uint32_t hz) {
    dimmer_command cmd={0}; cmd.kind=DIMMER_CMD_PWM; cmd.request_id=all_channels_request=++request_id; cmd.pwm_hz=(uint16_t)hz;
    if(dimmer_runtime_debug_submit(&cmd)) out("PWM: %lu Hz requested (not stored, see 'stat')\r\n",(unsigned long)hz);
    else out("PWM: queue full\r\n");
}
/** @brief "curve": channel function (0 CIE, 1 linear, 2 on/off); keeps enabled and trip current (DIMMER_CMD_OUTPUT).
 *  "switch" keeps the curve for a later return to dimming. */
static void curve_cmd(int ch, uint32_t function) {
    output_config oc; dimmer_runtime_output_config(&oc);
    dimmer_command cmd={0}; cmd.kind=DIMMER_CMD_OUTPUT; cmd.request_id=++request_id; cmd.channel=(unsigned)ch;
    cmd.on=((oc.enabled>>ch)&1u)!=0u; cmd.trip_ma=oc.trip_ma[ch];
    cmd.linear=function==2u ? ((oc.linear>>ch)&1u)!=0u : function==1u; cmd.on_off=function==2u;
    static const char *const text[]={"dimming, CIE 1931","dimming, linear","on/off (no dimming)"};
    if(dimmer_runtime_debug_submit(&cmd)) out("CH%d: %s requested (stored after 2 s)\r\n",ch+1,text[function>2u ? 2u : function]);
    else out("CH%d: queue full\r\n",ch+1);
}
/** @brief "hwtrip": shows the hardware trip current (highest channel trip + 1 A, 2500..9500 mA). */
static void hwtrip_cmd(void) {
    output_config oc; dimmer_runtime_output_config(&oc);
    out("HW trip %u mA (highest channel + 1 A; Rev 0.5: no effect), channel trips %u %u %u %u mA\r\n",output_config_hw_trip(&oc),
        oc.trip_ma[0],oc.trip_ma[1],oc.trip_ma[2],oc.trip_ma[3]);
}
/** @brief "start": start option of all channels (DIMMER_CMD_START). */
static void start_cmd(uint32_t off) {
    dimmer_command cmd={0}; cmd.kind=DIMMER_CMD_START; cmd.request_id=all_channels_request=++request_id; cmd.start_off=off!=0u;
    if(dimmer_runtime_debug_submit(&cmd)) out("Start: %s requested (stored after 2 s)\r\n",off ? "all off" : "last state");
    else out("Start: queue full\r\n");
}
/** @brief "name": name of channel @p ch (DIMMER_CMD_NAME). */
static void name_cmd(int ch, const char *text) {
    dimmer_command cmd={0}; cmd.kind=DIMMER_CMD_NAME; cmd.request_id=++request_id; cmd.channel=(unsigned)ch;
    cmd.name_length=(uint8_t)strlen(text); memcpy(cmd.name,text,cmd.name_length);
    if(dimmer_runtime_debug_submit(&cmd)) out("CH%d: name \"%s\" requested (stored after 2 s)\r\n",ch+1,text);
    else out("CH%d: queue full\r\n",ch+1);
}
/** @brief "unlock": release channel @p ch until reset; @p limit_ma != 0 sets a new trip current. */
static void unlock_cmd(int ch, uint32_t limit_ma) {
    if(limit_ma && !output_stage_set_trip((unsigned)ch,limit_ma)) { out("Unlock: trip current out of range\r\n"); return; }
    if(load_ch>=0 && load_ch/2==ch/2) load_stop("unlock");
    (void)output_stage_release((unsigned)ch);
    out("CH%d released until reset: ON via buttons/ch/CAN/BLE is real, trips above %u mA (peak) or IS >= %u mV.\r\n",
        ch+1,output_stage_trip((unsigned)ch),IS_SATURATION_MV);
    /* Clear a latched fault (e.g. an earlier trip); only possible while the channel is OFF. */
    dimmer_command cmd={DIMMER_CMD_RESET_FAULT,++request_id,(unsigned)ch,false,0,0,false};
    if(!dimmer_runtime_debug_submit(&cmd)) out("CH%d: queue full, fault not cleared\r\n",ch+1);
    out("  Fault of CH%d is cleared if it is OFF. A pending restore switches it on within 100 ms.\r\n",ch+1);
}
/** @brief Checks one IS reading of channel @p ch that the dimmer switched on, while "trace" owns the BTS; trips it if needed. */
static void trace_guard(int ch, bool ok, uint32_t mv) {
    uint32_t fault=0;
    if(!ok) fault=DIMMER_FAULT_DRIVER;
    else if(mv>=IS_SATURATION_MV) fault=DIMMER_FAULT_OVERCURRENT|DIMMER_FAULT_DRIVER;
    else if(is_ma(mv)>output_stage_trip((unsigned)ch)) fault=DIMMER_FAULT_OVERCURRENT;
    if(!fault) return;
    in_port[ch]->BSRR=1u<<(in_pin[ch]+16u);
    dimmer_runtime_trip((unsigned)ch,fault);
}

/* ------------------------------------------------------------------ trace */

/** @brief Size of the trace buffer in samples (4 bytes each). */
#define TRACE_MAX_SAMPLES 1024u
/** @brief One sample: bits 31..12 time in us since the start (max. 1048575), bits 11..0 raw ADC value. */
static uint32_t trace_buf[TRACE_MAX_SAMPLES];

/** @brief Runs the load/unlock supervision while the console is busy (every 10 ms). */
static void supervise(uint32_t *last_ms) {
    if((uint32_t)(now_ms()-*last_ms)<10u) return;
    *last_ms=now_ms();
    load_poll();
}
/** @brief Free TX space put_wait() leaves for messages of the supervision (trip reports). */
#define TX_RESERVE 256u
/** @brief Waits until @p len bytes (plus TX_RESERVE) fit into the TX ring, then queues them. @return false if 'q' or Ctrl+C was received. */
static bool put_wait(const char *s, size_t len, uint32_t *last_ms) {
    while(TX_SIZE-(tx_head-tx_tail)<len+TX_RESERVE) { vTaskDelay(1); supervise(last_ms); }
    put(s,len);
    bool abort=false;
    while(rx_tail!=rx_head) { char c=(char)rx_buf[rx_tail&(RX_SIZE-1u)]; rx_tail++; if(c=='q' || c=='Q' || c==0x03) abort=true; }
    return !abort;
}
/** @brief printf variant of put_wait() (one line up to 191 characters). */
static bool out_wait(uint32_t *last_ms, const char *fmt, ...) __attribute__((format(printf,2,3)));
static bool out_wait(uint32_t *last_ms, const char *fmt, ...) {
    char line[192];
    va_list ap;
    va_start(ap,fmt);
    int n=vsnprintf(line,sizeof line,fmt,ap);
    va_end(ap);
    if(n<0) return true;
    return put_wait(line,(size_t)n<sizeof line ? (size_t)n : sizeof line-1u,last_ms);
}
/** @brief Starts the DWT cycle counter if needed. @return false if the core has none. */
static bool cycles_start(void) {
    DCB->DEMCR|=DCB_DEMCR_TRCENA_Msk;
    if(DWT->CTRL&DWT_CTRL_NOCYCCNT_Msk) return false;
    DWT->CTRL|=DWT_CTRL_CYCCNTENA_Msk;
    return true;
}

/** @brief "trace": records the IS reading of channel @p ch for @p ms ms every @p us us (0 = as fast as possible) and prints it as CSV. */
static void trace_cmd(int ch, uint32_t ms, uint32_t us) {
    int other=ch^1;
    unsigned rank=ch<2 ? AIN_IS_A : AIN_IS_B;
    char bts=ch<2 ? 'A' : 'B';
    if(!adc_running()) { out("Trace not possible: ADC not running\r\n"); return; }
    if(load_ch==other) { out("Trace not possible: load test on CH%d uses IS_%c\r\n",other+1,bts); return; }
    if((in_port[other]->ODR>>in_pin[other])&1u) { out("Trace not possible: CH%d is on and uses IS_%c\r\n",other+1,bts); return; }
    if(!cycles_start()) { out("Trace not possible: no DWT cycle counter\r\n"); return; }
    /* DEN/DSEL like "diag" unless a load test of this channel owns them. An unlocked channel keeps them set (the
     * dimmer sets the same pins when it switches on), otherwise the previous levels are restored afterwards. */
    GPIO_TypeDef *dsel_port=ch<2 ? GPIOD : GPIOC, *den_port=ch<2 ? GPIOB : GPIOC;
    unsigned dsel_pin=ch<2 ? 2u : 15u, den_pin=ch<2 ? 9u : 14u;
    bool own=load_ch!=ch, restore=own && !((in_port[ch]->ODR>>in_pin[ch])&1u);
    if(own) output_stage_debug_claim((unsigned)ch/2u,true); /* the measurement task leaves DSEL alone */
    unsigned old_dsel=odr(dsel_port,dsel_pin), old_den=odr(den_port,den_pin);
    bool high=(ch%2)==0;
    if(own) {
        dsel_port->BSRR=high ? 1u<<dsel_pin : 1u<<(dsel_pin+16u);
        den_port->BSRR=1u<<den_pin;
        if(old_den==0u || old_dsel!=(high ? 1u : 0u)) vTaskDelay(pdMS_TO_TICKS(2)); /* IS settling */
    }
    out("Trace CH%d (IS_%c) %lu ms, %s ...\r\n",ch+1,bts,(unsigned long)ms,us ? "fixed interval" : "as fast as possible");

    const uint32_t cyc_us=SystemCoreClock/1000000u, duration=ms*1000u;
    uint32_t n=0, next=0, elapsed=0, last_poll=now_ms(), overruns=output_stage_adc_overruns();
    const char *end="duration";
    uint32_t c0=DWT->CYCCNT;
    for(;;) {
        elapsed=(DWT->CYCCNT-c0)/cyc_us;
        if(elapsed>=duration) break;
        if(n>=TRACE_MAX_SAMPLES) { end="buffer_full"; break; }
        supervise(&last_poll);
        if(us && elapsed<next) { if(next-elapsed>=2000u) vTaskDelay(1); continue; }
        uint16_t raw[AIN_COUNT];
        uint32_t t=(DWT->CYCCNT-c0)/cyc_us;
        bool ok=adc_read_ranks(raw,rank+1u);
        uint32_t mv=ok ? to_mv(raw[rank]) : 0u;
        if(load_ch==ch) load_check(ok,mv);
        else if(own && ((in_port[ch]->ODR>>in_pin[ch])&1u)) trace_guard(ch,ok,mv);
        if(!ok) { end="adc_error"; break; }
        trace_buf[n++]=(t<0x100000u ? t : 0xFFFFFu)<<12 | (raw[rank]&0xFFFu);
        if(us) { next+=us; if(next<=t) next=t+us; }
    }
    overruns=output_stage_adc_overruns()-overruns;
    if(restore) {
        dsel_port->BSRR=old_dsel ? 1u<<dsel_pin : 1u<<(dsel_pin+16u);
        den_port->BSRR=old_den ? 1u<<den_pin : 1u<<(den_pin+16u);
    }
    if(own) output_stage_debug_claim((unsigned)ch/2u,false);

    uint32_t span=n>1u ? (trace_buf[n-1u]>>12)-(trace_buf[0]>>12) : 0u;
    uint32_t rate=span ? (uint32_t)(((uint64_t)(n-1u)*1000000u+span/2u)/span) : 0u;
    bool go=out_wait(&last_poll,"# trace CH%d IS_%c samples=%lu duration_us=%lu rate_hz=%lu rsense=%u kilis=%u\r\n",ch+1,bts,
        (unsigned long)n,(unsigned long)elapsed,(unsigned long)rate,DIMMER_IS_RSENSE_OHM,BTS_KILIS);
    if(go) go=out_wait(&last_poll,"# stop=%s adc_overruns=%lu ('q' aborts the output)\r\n",end,(unsigned long)overruns);
    if(go) go=out_wait(&last_poll,"t_us,raw,mv,ma\r\n");
    uint32_t min_ma=UINT32_MAX, max_ma=0;
    uint64_t sum_ma=0;
    for(uint32_t i=0; i<n; i++) {
        uint16_t raw=(uint16_t)(trace_buf[i]&0xFFFu);
        uint32_t mv=to_mv(raw), ma=is_ma(mv);
        if(ma<min_ma) min_ma=ma;
        if(ma>max_ma) max_ma=ma;
        sum_ma+=ma;
        if(go) go=out_wait(&last_poll,"%lu,%u,%lu,%lu\r\n",(unsigned long)(trace_buf[i]>>12),raw,(unsigned long)mv,(unsigned long)ma);
    }
    if(!n) min_ma=0;
    if(go) (void)out_wait(&last_poll,"# end\r\n");
    else (void)out_wait(&last_poll,"\r\n# aborted\r\n");
    (void)out_wait(&last_poll,"Trace CH%d: %lu samples in %lu.%03lu ms (%lu Hz), min %lu mA, mean %lu mA, max %lu mA\r\n",ch+1,(unsigned long)n,
        (unsigned long)(elapsed/1000u),(unsigned long)(elapsed%1000u),(unsigned long)rate,(unsigned long)min_ma,
        (unsigned long)(n ? sum_ma/n : 0u),(unsigned long)max_ma);
    if(n>=TRACE_MAX_SAMPLES) (void)out_wait(&last_poll,"  Buffer full (%u samples): use a sample interval, e.g. 'trace %d %lu %lu'\r\n",TRACE_MAX_SAMPLES,ch+1,
        (unsigned long)ms,(unsigned long)((duration+TRACE_MAX_SAMPLES-1u)/TRACE_MAX_SAMPLES));
}

/* ------------------------------------------------------------------ BLE (Proteus IV, ble_runtime.c) */

/** @brief Level of input pin @p pin of port @p p (IDR). */
static unsigned idr(const GPIO_TypeDef *p, unsigned pin) { return (p->IDR>>pin)&1u; }
/** @brief "ble": state of the BLE driver (ble_runtime.c), or restart of the module. */
static void ble_cmd(uint32_t sub, uint32_t arg) {
    if(sub==DEBUG_BLE_RESET) { ble_runtime_restart(); out("BLE: module restart requested\r\n"); return; }
    if(sub==DEBUG_BLE_SECFLAGS) { ble_runtime_set_secflags((uint8_t)arg); out("BLE: SecFlags %lu requested (module restarts; see 'ble')\r\n",(unsigned long)arg); return; }
    if(sub==DEBUG_BLE_PIN) {
        char pin[8]; (void)snprintf(pin,sizeof pin,"%06lu",(unsigned long)arg);
        if(ble_runtime_set_pin(pin)) out("BLE: new PIN %s requested (stored, bonds deleted when no link is open; see 'ble')\r\n",pin);
        else out("BLE: PIN request refused (previous one still pending)\r\n");
        return;
    }
    if(sub==DEBUG_BLE_UNBOND) { ble_runtime_unbond(); out("BLE: delete bonds requested (runs when no link is open; see 'ble')\r\n"); return; }
    static const char *const state[]={"OFF","STARTING","CONFIG","READY (advertising)","CONNECTED","LINK OPEN","ERROR (no answer)"};
    ble_runtime_info b;
    ble_runtime_get_info(&b);
    out("BLE: %s, name \"%s\", starts %lu\r\n",(unsigned)b.state<sizeof state/sizeof state[0] ? state[b.state] : "?",b.name,(unsigned long)b.starts);
    if(b.state>=BLE_MODULE_CONNECTED && b.state<=BLE_MODULE_LINK_OPEN) out("     connection %u, max. payload %u bytes\r\n",b.conn_id,b.max_payload);
    out("     messages RX %lu TX %lu dropped %lu, frame errors %lu, UART errors %lu\r\n",(unsigned long)b.rx_messages,
        (unsigned long)b.tx_messages,(unsigned long)b.tx_dropped,(unsigned long)b.frame_errors,(unsigned long)b.uart_errors);
    out("     security: SecFlags %d, bonds %d, last pairing status %u level %u (%lu events), passkey requests %lu, unbond %d, set %d\r\n",
        b.sec_flags,b.bonds,b.security_status,b.security_level,(unsigned long)b.security_events,(unsigned long)b.passkey_events,b.unbond_result,b.secflags_result);
    out("     PIN: %s, set PIN %d, record store %s, factory reset %d\r\n",b.pin_default ? "factory (123456)" : "own",b.pin_result,
        b.security_store==0xFFu ? "-" : store_text((store_result)b.security_store),b.factory_result);
    out("     /RESET (PA15) %u, UART_EN (PC10, 0 = on) %u, MODE_0 %u, MODE_1 %u, LED_0 (PC6) %u, LED_1 (PC7) %u\r\n",
        odr(GPIOA,15),odr(GPIOC,10),odr(GPIOC,11),odr(GPIOC,12),idr(GPIOC,6),idr(GPIOC,7));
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
    case DEBUG_CMD_BLE: ble_cmd(c.value,c.limit); break;
    case DEBUG_CMD_LOAD: load_cmd(c.channel,c.value,c.limit); break;
    case DEBUG_CMD_UNLOCK: unlock_cmd(c.channel,c.limit); break;
    case DEBUG_CMD_TRACE: trace_cmd(c.channel,c.value,c.limit); break;
    case DEBUG_CMD_FREQ: freq_cmd(c.value); break;
    case DEBUG_CMD_CURVE: curve_cmd(c.channel,c.value); break;
    case DEBUG_CMD_HWTRIP: hwtrip_cmd(); break;
    case DEBUG_CMD_START: start_cmd(c.value); break;
    case DEBUG_CMD_NAME: name_cmd(c.channel,c.text); break;
    case DEBUG_CMD_DSEL:
        output_stage_dsel_hold(c.channel);
        if(c.channel<0) out("DSEL: automatic alternation\r\n");
        else out("DSEL: held on CH%d, CH%d of this BTS is NOT measured/supervised ('dsel auto' ends)\r\n",c.channel+1,(c.channel^1)+1);
        break;
    case DEBUG_CMD_FACTORY: {
        static const char level[]={'?','A','B','C'};
        load_stop("factory reset");
        out("Factory reset %c: removing settings, then restart...\r\n",level[c.value&3u]);
        for(unsigned i=0;i<20u && tx_head!=tx_tail;i++) vTaskDelay(pdMS_TO_TICKS(5));
        if(!storage_service_factory_reset(factory_reset_keys((factory_level)c.value))) { out("Factory reset refused (storage not usable or busy)\r\n"); break; }
        for(unsigned i=0;i<100u;i++) vTaskDelay(pdMS_TO_TICKS(10)); /* the storage task restarts the MCU */
        out("Factory reset failed: %s\r\n",store_text(storage_service_factory_result()));
        break;
    }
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
    static ble_module_state ble_state=BLE_MODULE_OFF;
    static uint32_t ble_security, ble_passkey;
    uint32_t t=now_ms();
    ble_runtime_info b; ble_runtime_get_info(&b);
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
           s[i].low_light!=last[i].low_light || s[i].faults!=last[i].faults) {
            char lv[12],lastv[12],low[12];
            pct_text(lv,sizeof lv,s[i].level); pct_text(lastv,sizeof lastv,s[i].brightness); pct_text(low,sizeof low,s[i].low_light);
            out("[%lu.%03lu] CH%u %s %s %% (LAST %s %%, low light %s %%) faults 0x%lX\r\n",
                (unsigned long)(t/1000u),(unsigned long)(t%1000u),i+1u,s[i].on ? "ON" : "OFF",lv,lastv,low,
                (unsigned long)s[i].faults);
        }
    }
    if(sv!=saves) {
        if(st==STORE_OK) out("[%lu.%03lu] Storage: saved (OK)\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u));
        else out("[%lu.%03lu] Storage: save failed (%s)\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u),store_text(st));
    } else if(st!=storage) out("[%lu.%03lu] Storage: %s\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u),store_text(st));
    if(ce!=can_error) out("[%lu.%03lu] CAN: %s\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u),ce ? "ERROR" : "ok");
    if(b.state!=ble_state) {
        static const char *const text[]={"off","starting","config","advertising","connected","link open","ERROR (no answer)"};
        out("[%lu.%03lu] BLE: %s\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u),(unsigned)b.state<sizeof text/sizeof text[0] ? text[b.state] : "?");
        ble_state=b.state;
    }
    if(b.security_events!=ble_security) {
        out("[%lu.%03lu] BLE: pairing/security status %u, level %u\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u),b.security_status,b.security_level);
        ble_security=b.security_events;
    }
    if(b.passkey_events!=ble_passkey) {
        out("[%lu.%03lu] BLE: passkey requested by the peer (module answers with the stored PIN)\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u));
        ble_passkey=b.passkey_events;
    }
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
    uint32_t v1=vin_mv(to_mv(raw[AIN_VIN1])), v2=vin_mv(to_mv(raw[AIN_VIN2]));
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
        while(dimmer_runtime_debug_reply(&r)) {
            if(r.request_id==all_channels_request) out("All channels: %s\r\n",result_text(r.result));
            else out("CH%u: %s\r\n",r.channel+1u,result_text(r.result));
        }
        load_poll();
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
