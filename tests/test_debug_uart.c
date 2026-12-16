/* Exercise the actual debug transport with missing interrupts and HAL errors. */
#include "debug_uart.h"
#include "mx_usart2.h"
#include "stm32c5xx.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static hal_uart_handle_t port;
fake_usart peripheral;
unsigned irq;
static uint8_t *rx;
static uint32_t length;
static bool fail_rx,fail_tx;

hal_uart_handle_t *mx_usart2_uart_gethandle(void) { return &port; }
int HAL_UART_Receive_IT(hal_uart_handle_t *h,uint8_t *p,uint32_t n) {
    assert(n==1 && h==&port);
    if(fail_rx || h->rx) return HAL_BUSY;
    rx=p; h->rx=1; peripheral.CR1=USART_CR1_RXNEIE_RXFNEIE;
    return HAL_OK;
}
int HAL_UART_Transmit_IT(hal_uart_handle_t *h,const uint8_t *p,uint32_t n) {
    assert(h==&port && !h->tx && p && n);
    if(fail_tx) return HAL_BUSY;
    length=n; h->tx=1;
    return HAL_OK;
}
int HAL_UART_AbortReceive(hal_uart_handle_t *h) {
    h->rx=0; peripheral.CR1=0; return HAL_OK;
}
int HAL_UART_AbortTransmit(hal_uart_handle_t *h) { h->tx=0; return HAL_OK; }

static void receive(uint8_t b) {
    assert(port.rx && irq);
    *rx=b; port.rx=0;
    HAL_UART_RxCpltCallback(&port,1,0);
}

int main(void) {
    assert(debug_uart_init());
    debug_uart_poll(0);
    for(unsigned i=0;i<256u;i++) receive((uint8_t)i);
    for(int i=0;i<256;i++) assert(debug_uart_read()==i);
    assert(debug_uart_read()==DEBUG_UART_EMPTY && !dimmer_debug_rx_lost);
    for(unsigned i=0;i<257u;i++) receive(42);
    assert(debug_uart_read()==DEBUG_UART_LOST && debug_uart_read()==DEBUG_UART_EMPTY);
    HAL_UART_ErrorCallback(&port);
    fail_rx=true;
    debug_uart_poll(10); debug_uart_poll(20);
    assert(!port.rx && debug_rx_errors>=3);
    fail_rx=false; debug_uart_poll(30);
    assert(port.rx && debug_rx_restarts==1 && debug_uart_read()==DEBUG_UART_LOST);
    irq=0; peripheral.CR1=0; debug_uart_poll(40);
    assert(irq && debug_rx_restarts==2 && debug_uart_read()==DEBUG_UART_LOST);
    receive(65); assert(debug_uart_read()==65);
    debug_uart_put("lost",4); debug_uart_put("next",4);
    debug_uart_poll(UINT32_MAX-99u);
    debug_uart_poll(249);
    assert(!debug_tx_restarts);
    debug_uart_poll(250);
    assert(debug_tx_restarts==1 && dimmer_debug_tx_dropped==1 && port.tx && length==4);
    port.tx=0; HAL_UART_TxCpltCallback(&port);
    assert(debug_uart_free()==DEBUG_TX_SIZE && port.rx);
    fail_tx=true; debug_uart_put("retry",5); debug_uart_poll(300);
    fail_tx=false; debug_uart_poll(310);
    assert(port.tx && length==5);
    port.tx=0; HAL_UART_TxCpltCallback(&port);
    char full[DEBUG_TX_SIZE]; memset(full,1,sizeof full);
    debug_uart_put(full,sizeof full); debug_uart_poll(320);
    debug_uart_put("overflow",8);
    assert(!debug_uart_free() && dimmer_debug_tx_dropped==2);
    while(port.tx) { port.tx=0; HAL_UART_TxCpltCallback(&port); }
    assert(debug_uart_free()==DEBUG_TX_SIZE);
    puts("PASS: UART stalls, retry, tick wrap, RX rearming and overflow");
    return 0;
}
