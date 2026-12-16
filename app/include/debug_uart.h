/* Debug-only USART2 transport. One task, one IRQ. */
#ifndef DIMMER_DEBUG_UART_H
#define DIMMER_DEBUG_UART_H
#include "debug_console.h"
#include <stddef.h>
#include <stdint.h>

#define DEBUG_RX_SIZE 256u
#define DEBUG_TX_SIZE 2048u
#define DEBUG_UART_EMPTY (-1)
#define DEBUG_UART_LOST (-2)

extern volatile uint32_t dimmer_debug_tx_dropped, dimmer_debug_rx_lost;
extern volatile uint32_t debug_tx_errors, debug_rx_errors, debug_tx_restarts, debug_rx_restarts;
bool debug_uart_init(void);
void debug_uart_poll(uint32_t now);
void debug_uart_put(const char *s,size_t len);
uint32_t debug_uart_free(void);
int debug_uart_read(void);
#endif
