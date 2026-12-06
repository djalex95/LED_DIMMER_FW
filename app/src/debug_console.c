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

#define TX_SIZE 2048u /**< TX ring size, power of two. */
#define RX_SIZE 64u   /**< RX ring size, power of two. */

/** @brief Counters for the debugger and "stat". */
volatile uint32_t dimmer_debug_tx_dropped, dimmer_debug_rx_lost;
/* CAN runtime counters (can_runtime.c). */
extern volatile uint32_t dimmer_can_rx_dropped, dimmer_can_hw_lost, dimmer_can_bus_offs, dimmer_can_reply_mismatch;
/* Control task (dimmer_runtime.c). */
extern volatile uint32_t dimmer_control_cycles;
extern volatile store_result dimmer_storage_status;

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
    static const char *const t[]={"OK","LEER","DEFEKT","NICHT UNTERSTUETZT","IO-FEHLER","NICHT GEFUNDEN","UNGUELTIG","VOLL","NICHT BEREIT"};
    return (unsigned)r<sizeof t/sizeof t[0] ? t[r] : "?";
}
/** @brief Text for a dimmer result. */
static const char *result_text(dimmer_result r) {
    static const char *const t[]={"OK","UNGUELTIG","GESPERRT (Fehler)","NOT_READY (Ausgaenge gesperrt)","IO-FEHLER"};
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
    if(!calibrated) out("ADC: Kalibrierung fehlgeschlagen\r\n");
    if(!adc_ok) out("ADC: Start fehlgeschlagen\r\n");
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
    out("\r\n=== LED-Dimmer App " DIMMER_APP_VERSION_TEXT " (Bootloader-Schnittstelle " DIMMER_BOOT_VERSION_TEXT ") ===\r\n");
    out("Reset:%s%s%s%s%s%s (RSR 0x%08lX)\r\n",
        rsr&RCC_RSR_BORRSTF ? " POR/BOR" : "", rsr&RCC_RSR_PINRSTF ? " PIN" : "",
        rsr&RCC_RSR_SFTRSTF ? " SOFTWARE" : "", rsr&RCC_RSR_IWDGRSTF ? " IWDG" : "",
        rsr&RCC_RSR_WWDGRSTF ? " WWDG" : "", rsr&RCC_RSR_LPWRRSTF ? " LOW-POWER" : "", (unsigned long)rsr);
    out("Start: %s (VTOR 0x%08lX), R_SENSE %u Ohm\r\n",
        SCB->VTOR==0x08012000u ? "ueber Bootloader" : "direkt (ohne Bootloader)", (unsigned long)SCB->VTOR, DIMMER_IS_RSENSE_OHM);
    out("Ausgaenge: EIN ist gesperrt (Bring-up), AUS ist echt. 'help' fuer Befehle.\r\n");
}
/** @brief Command list. */
static void help(void) {
    out("Befehle (Kanal 1..4 wie auf der Platine):\r\n"
        "  stat            Version, Laufzeit, Speicher, CAN, Kanaele\r\n"
        "  adc             ADC-Rohwerte VIN1/VIN2/IS_A/IS_B\r\n");
    out("  bts             BTS7020-Pins (IN, DEN, DSEL) und IS\r\n"
        "  ch <n> <0..100> Kanal ueber den Dimmer schalten (0/off = aus)\r\n"
        "  pwm <n> <0..100>, pwm off  nur PWM (TIM8), BTS bleibt aus\r\n");
    out("  diag <n>, diag off  DEN/DSEL fuer IS-Messung von Kanal n\r\n"
        "  mon <ms>        Statuszeile alle ms (100..10000, 0 = aus)\r\n"
        "  log on|off      Ereignisse (Taster, Kanaele, Speicher, CAN)\r\n"
        "  reset           Neustart\r\n");
}
/** @brief Channel states (one line per channel). */
static void channels(void) {
    dimmer_channel s[DIMMER_CHANNELS];
    dimmer_runtime_get_state(s);
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
        char lv[12],last[12],low[12];
        pct_text(lv,sizeof lv,s[i].level); pct_text(last,sizeof last,s[i].brightness); pct_text(low,sizeof low,s[i].low_light);
        out("  K%u %-3s %s %% (LAST %s %%, Low-Light %s %%) Fehler 0x%lX\r\n",i+1u,s[i].on ? "EIN" : "AUS",
            lv,last,low,(unsigned long)s[i].faults);
    }
}
/** @brief "stat". */
static void stat(void) {
    uint32_t t=now_ms();
    out("App " DIMMER_APP_VERSION_TEXT ", Laufzeit %lu.%03lu s, Regelzyklen %lu\r\n",
        (unsigned long)(t/1000u),(unsigned long)(t%1000u),(unsigned long)dimmer_control_cycles);
    out("Speicher: %s\r\n",store_text(dimmer_storage_status));
    out("CAN: %s, RX verworfen %lu, HW verloren %lu, Bus-off %lu, Antwortfehler %lu\r\n",
        can_runtime_error() ? "FEHLER" : "ok",(unsigned long)dimmer_can_rx_dropped,(unsigned long)dimmer_can_hw_lost,
        (unsigned long)dimmer_can_bus_offs,(unsigned long)dimmer_can_reply_mismatch);
    out("Debug-UART: TX verworfen %lu, RX verloren %lu\r\n",(unsigned long)dimmer_debug_tx_dropped,(unsigned long)dimmer_debug_rx_lost);
    channels();
}
/** @brief "adc". */
static void adc_cmd(void) {
    uint16_t raw[AIN_COUNT];
    if(!adc_read(raw)) { out("ADC: keine Messung (nicht gestartet oder Timeout)\r\n"); return; }
    for(unsigned i=0;i<AIN_COUNT;i++) {
        uint32_t mv=to_mv(raw[i]);
        if(i<=AIN_VIN2) out("  %s raw %4u = %4lu mV am Pin, Versorgung ca. %lu.%02lu V\r\n",ain_name[i],raw[i],
            (unsigned long)mv,(unsigned long)(mv*VIN_DIVIDER/1000u),(unsigned long)(mv*VIN_DIVIDER%1000u/10u));
        else out("  %s raw %4u = %4lu mV, Strom ca. %lu mA%s\r\n",ain_name[i],raw[i],(unsigned long)mv,
            (unsigned long)is_ma(mv),mv>=IS_SATURATION_MV ? "  SAETTIGUNG (BTS-Fehler/Ueberstrom?)" : "");
    }
}
/** @brief "bts": pin states of both BTS7020 and their IS readings. */
static void bts_cmd(void) {
    out("BTS A (Q1): IN0(K2) %u IN1(K1) %u DEN %u DSEL %u -> IS_A zeigt K%u\r\n",odr(GPIOB,7),odr(GPIOB,8),odr(GPIOB,9),
        odr(GPIOD,2),odr(GPIOD,2) ? 1u : 2u);
    out("BTS B (Q2): IN0(K4) %u IN1(K3) %u DEN %u DSEL %u -> IS_B zeigt K%u\r\n",odr(GPIOE,2),odr(GPIOC,13),odr(GPIOC,14),
        odr(GPIOC,15),odr(GPIOC,15) ? 3u : 4u);
    out("PWM TIM8: %s, CCR1..4 %lu %lu %lu %lu von %lu\r\n",(TIM8->BDTR&TIM_BDTR_MOE) ? "aktiv" : "aus",
        (unsigned long)TIM8->CCR1,(unsigned long)TIM8->CCR2,(unsigned long)TIM8->CCR3,(unsigned long)TIM8->CCR4,
        (unsigned long)(TIM8->ARR+1u));
    adc_cmd();
}
/** @brief "pwm": raw TIM8 duty for one channel, or all PWM off. BTS7020 inputs are not touched. */
static void pwm_cmd(int ch, uint32_t pct) {
    if(ch<0) {
        taskENTER_CRITICAL();
        TIM8->CCR1=0; TIM8->CCR2=0; TIM8->CCR3=0; TIM8->CCR4=0;
        TIM8->BDTR&=~TIM_BDTR_MOE; TIM8->CR1&=~TIM_CR1_CEN;
        taskEXIT_CRITICAL();
        out("PWM aus\r\n");
        return;
    }
    static const uint32_t enable[DIMMER_CHANNELS]={TIM_CCER_CC1E,TIM_CCER_CC2E,TIM_CCER_CC3E,TIM_CCER_CC4E};
    uint32_t value=(TIM8->ARR+1u)*pct/100u;
    taskENTER_CRITICAL();
    switch(ch) { case 0: TIM8->CCR1=value; break; case 1: TIM8->CCR2=value; break; case 2: TIM8->CCR3=value; break; default: TIM8->CCR4=value; break; }
    TIM8->CCER|=enable[ch];
    TIM8->BDTR|=TIM_BDTR_MOE;
    TIM8->CR1|=TIM_CR1_CEN;
    taskEXIT_CRITICAL();
    out("PWM K%d = %lu %% (CCR %lu), BTS bleibt aus\r\n",ch+1,(unsigned long)pct,(unsigned long)value);
}
/** @brief "diag": DEN/DSEL so that IS of the BTS shows channel @p ch; -1 switches DEN of both off. */
static void diag_cmd(int ch) {
    if(ch<0) {
        GPIOB->BSRR=1u<<(9+16); GPIOC->BSRR=1u<<(14+16);
        out("DEN A/B aus\r\n");
        return;
    }
    /* K1 = IN1_A (DSEL_A high), K2 = IN0_A (DSEL_A low), K3 = IN1_B (DSEL_B high), K4 = IN0_B (DSEL_B low). */
    bool high=(ch%2)==0;
    if(ch<2) { GPIOD->BSRR=high ? 1u<<2 : 1u<<(2+16); GPIOB->BSRR=1u<<9; }
    else { GPIOC->BSRR=high ? 1u<<15 : 1u<<(15+16); GPIOC->BSRR=1u<<14; }
    out("DEN %c an, DSEL %c = %u -> IS_%c zeigt K%d\r\n",ch<2 ? 'A' : 'B',ch<2 ? 'A' : 'B',high ? 1u : 0u,ch<2 ? 'A' : 'B',ch+1);
}

/* ------------------------------------------------------------------ task */

static uint32_t request_id=0x44000000u; /* "D...": debug requests, own reply queue */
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
    case DEBUG_CMD_MON: monitor_ms=c.value; monitor_last=now_ms(); out("Monitor %s\r\n",c.value ? "an" : "aus"); break;
    case DEBUG_CMD_LOG: log_on=c.value!=0u; out("Ereignisse %s\r\n",log_on ? "an" : "aus"); break;
    case DEBUG_CMD_CH: {
        dimmer_command cmd={DIMMER_CMD_SET,++request_id,(unsigned)c.channel,c.value>0u,(uint16_t)(c.value*100u),0,false};
        if(dimmer_runtime_debug_submit(&cmd)) out("K%d: Befehl gesendet (%lu %%)\r\n",c.channel+1,(unsigned long)c.value);
        else out("K%d: Warteschlange voll\r\n",c.channel+1);
        break;
    }
    case DEBUG_CMD_RESET: {
        out("Neustart...\r\n");
        for(unsigned i=0;i<20u && tx_head!=tx_tail;i++) vTaskDelay(pdMS_TO_TICKS(5));
        NVIC_SystemReset();
        break;
    }
    case DEBUG_CMD_UNKNOWN: out("Unbekannter Befehl, 'help' zeigt alle\r\n"); break;
    case DEBUG_CMD_BAD_ARGS: out("Falsche Parameter, 'help' zeigt alle\r\n"); break;
    }
}

/** @brief Line input with echo and backspace; executes complete lines. */
static void input(void) {
    static char line[DEBUG_CMD_MAX_LINE+1u];
    static unsigned len;
    static bool overflow;
    while(rx_tail!=rx_head) {
        char ch=(char)rx_buf[rx_tail&(RX_SIZE-1u)];
        rx_tail++;
        if(ch=='\r' || ch=='\n') {
            if(ch=='\n' && len==0u && !overflow) continue; /* CR LF from the terminal */
            out("\r\n");
            line[len]='\0';
            if(overflow) out("Zeile zu lang (max. %u Zeichen)\r\n",DEBUG_CMD_MAX_LINE);
            else execute(line);
            len=0; overflow=false;
        } else if(ch=='\b' || ch==0x7f) {
            if(len) { len--; out("\b \b"); }
        } else if(ch>=' ' && ch<0x7f) {
            if(len<DEBUG_CMD_MAX_LINE) { line[len++]=ch; put(&ch,1); }
            else overflow=true;
        }
    }
}

/** @brief Logs button edges, channel changes, storage and CAN state changes. */
static void events(void) {
    static uint8_t buttons;
    static dimmer_channel last[DIMMER_CHANNELS];
    static store_result storage=STORE_NOT_READY;
    static bool can_error, first=true;
    uint32_t t=now_ms();
    uint8_t mask=(uint8_t)((~GPIOA->IDR>>4)&15u);
    dimmer_channel s[DIMMER_CHANNELS];
    dimmer_runtime_get_state(s);
    store_result st=dimmer_storage_status;
    bool ce=can_runtime_error();
    if(first) { memcpy(last,s,sizeof last); buttons=mask; first=false; can_error=!ce; }
    if(!log_on) { memcpy(last,s,sizeof last); buttons=mask; storage=st; can_error=ce; return; }
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
        if((mask^buttons)&(1u<<i)) out("[%lu.%03lu] Taster %u %s\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u),
            i+1u,(mask&(1u<<i)) ? "gedrueckt" : "losgelassen");
        if(s[i].on!=last[i].on || s[i].level!=last[i].level || s[i].brightness!=last[i].brightness ||
           s[i].low_light!=last[i].low_light || s[i].faults!=last[i].faults) {
            char lv[12],lastv[12];
            pct_text(lv,sizeof lv,s[i].level); pct_text(lastv,sizeof lastv,s[i].brightness);
            out("[%lu.%03lu] K%u %s %s %% (LAST %s %%) Fehler 0x%lX\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u),
                i+1u,s[i].on ? "EIN" : "AUS",lv,lastv,(unsigned long)s[i].faults);
        }
    }
    if(st!=storage) out("[%lu.%03lu] Speicher: %s\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u),store_text(st));
    if(ce!=can_error) out("[%lu.%03lu] CAN: %s\r\n",(unsigned long)(t/1000u),(unsigned long)(t%1000u),ce ? "FEHLER" : "ok");
    memcpy(last,s,sizeof last); buttons=mask; storage=st; can_error=ce;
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
    out("[%lu.%03lu] VIN1 %lu.%02lu V VIN2 %lu.%02lu V IS_A %lu mV%s IS_B %lu mV%s K:%c%c%c%c\r\n",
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
        while(dimmer_runtime_debug_reply(&r)) out("K%u: %s\r\n",r.channel+1u,result_text(r.result));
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
