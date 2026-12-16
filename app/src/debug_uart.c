/* USART2 transport for J11. No DMA. All task-side HAL transitions
 * are serialized with the lowest-priority UART interrupt. */
#include "debug_uart.h"
#include "mx_usart2.h"
#include "FreeRTOS.h"
#include "task.h"
#include "stm32c5xx.h"

#if !defined(DIMMER_DEBUG_UART) || !DIMMER_DEBUG_UART || defined(DIMMER_RELEASE)
#error Debug UART must only be linked in a debug build
#endif

/* 2048 bytes at 115200 8N1 take at most 178 ms on the wire. */
#define TX_STALL_MS 350u
volatile uint32_t dimmer_debug_tx_dropped, dimmer_debug_rx_lost;
volatile uint32_t debug_tx_errors, debug_rx_errors, debug_tx_restarts, debug_rx_restarts;

static hal_uart_handle_t *uart;
static uint8_t tx_buf[DEBUG_TX_SIZE],rx_buf[DEBUG_RX_SIZE],rx_byte;
static volatile uint32_t tx_head,tx_tail,tx_busy,rx_head,rx_tail;
static volatile bool rx_fault,rx_bad;
static bool started,watching;
static uint32_t observed_tail,observed_at;

bool debug_uart_init(void) {
    uart=mx_usart2_uart_gethandle();
    if(!uart) return false;
    NVIC_SetPriority(USART2_IRQn,configLIBRARY_LOWEST_INTERRUPT_PRIORITY);
    NVIC_EnableIRQ(USART2_IRQn);
    return true;
}

static void kick(void) {
    if(tx_busy || tx_head==tx_tail || HAL_UART_GetTxState(uart)!=HAL_UART_TX_STATE_IDLE) return;
    uint32_t start=tx_tail&(DEBUG_TX_SIZE-1u),len=tx_head-tx_tail;
    if(len>DEBUG_TX_SIZE-start) len=DEBUG_TX_SIZE-start;
    if(HAL_UART_Transmit_IT(uart,&tx_buf[start],len)==HAL_OK) tx_busy=len;
    else debug_tx_errors++;
}

uint32_t debug_uart_free(void) { return DEBUG_TX_SIZE-(tx_head-tx_tail); }

void debug_uart_put(const char *s,size_t len) {
    if(!uart || !len) return;
    taskENTER_CRITICAL();
    if(len>debug_uart_free()) dimmer_debug_tx_dropped++;
    else {
        for(size_t i=0;i<len;i++) tx_buf[(tx_head+i)&(DEBUG_TX_SIZE-1u)]=(uint8_t)s[i];
        tx_head+=(uint32_t)len;
        kick();
    }
    taskEXIT_CRITICAL();
}

void HAL_UART_TxCpltCallback(hal_uart_handle_t *h) {
    if(h!=uart) return;
    tx_tail+=tx_busy; tx_busy=0;
    kick();
}

static void arm(void) {
    rx_fault=HAL_UART_Receive_IT(uart,&rx_byte,1)!=HAL_OK;
    if(rx_fault) debug_rx_errors++;
}

void HAL_UART_RxCpltCallback(hal_uart_handle_t *h,uint32_t size,hal_uart_rx_event_types_t event) {
    (void)event;
    if(h!=uart) return;
    if(size==1u && rx_head-rx_tail<DEBUG_RX_SIZE) {
        rx_buf[rx_head&(DEBUG_RX_SIZE-1u)]=rx_byte;
        rx_head++;
    } else {
        rx_bad=true;
        dimmer_debug_rx_lost++;
    }
    arm();
}

void HAL_UART_ErrorCallback(hal_uart_handle_t *h) {
    if(h!=uart) return;
    dimmer_debug_rx_lost++; debug_rx_errors++;
    rx_bad=true;
    rx_fault=true;
    /* Stop a noisy line from starving the task. Re-arm on the next poll. */
    (void)HAL_UART_AbortReceive(uart);
}

void USART2_IRQHandler(void) { if(uart) HAL_UART_IRQHandler(uart); }

int debug_uart_read(void) {
    int c=DEBUG_UART_EMPTY;
    taskENTER_CRITICAL();
    if(rx_bad) {
        rx_tail=rx_head;
        rx_bad=false;
        c=DEBUG_UART_LOST;
    } else if(rx_tail!=rx_head) {
        c=rx_buf[rx_tail&(DEBUG_RX_SIZE-1u)];
        rx_tail++;
    }
    taskEXIT_CRITICAL();
    return c;
}

void debug_uart_poll(uint32_t now) {
    taskENTER_CRITICAL();
    if(!NVIC_GetEnableIRQ(USART2_IRQn)) NVIC_EnableIRQ(USART2_IRQn);
    if(!started) {
        started=true;
        arm();
    } else if(rx_fault || HAL_UART_GetRxState(uart)!=HAL_UART_RX_STATE_ACTIVE ||
              !(USART2->CR1 & USART_CR1_RXNEIE_RXFNEIE)) {
        if(!rx_fault) { debug_rx_errors++; rx_bad=true; }
        (void)HAL_UART_AbortReceive(uart);
        arm();
        if(!rx_fault) debug_rx_restarts++;
    }
    if(tx_head==tx_tail) watching=false;
    else {
        if(!watching || tx_tail!=observed_tail) {
            watching=true;
            observed_at=now;
            observed_tail=tx_tail;
        } else if(now-observed_at>=TX_STALL_MS) {
            debug_tx_errors++;
            (void)HAL_UART_AbortTransmit(uart);
            /* The prefix may already have reached the terminal. Do not replay it. */
            if(tx_busy) { tx_tail+=tx_busy; tx_busy=0; dimmer_debug_tx_dropped++; }
            debug_tx_restarts++;
            watching=false;
        }
        kick();
    }
    taskEXIT_CRITICAL();
}
