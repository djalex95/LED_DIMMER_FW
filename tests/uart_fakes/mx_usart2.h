#pragma once
#include <stdint.h>
typedef struct { unsigned tx,rx; } hal_uart_handle_t;
typedef int hal_uart_rx_event_types_t;
enum { HAL_OK, HAL_BUSY };
enum { HAL_UART_TX_STATE_IDLE=0, HAL_UART_RX_STATE_ACTIVE=1 };
hal_uart_handle_t *mx_usart2_uart_gethandle(void);
#define HAL_UART_GetRxState(h) ((h)->rx)
#define HAL_UART_GetTxState(h) ((h)->tx)
int HAL_UART_Receive_IT(hal_uart_handle_t *,uint8_t *,uint32_t);
int HAL_UART_Transmit_IT(hal_uart_handle_t *,const uint8_t *,uint32_t);
int HAL_UART_AbortReceive(hal_uart_handle_t *);
int HAL_UART_AbortTransmit(hal_uart_handle_t *);
void HAL_UART_TxCpltCallback(hal_uart_handle_t *);
void HAL_UART_RxCpltCallback(hal_uart_handle_t *,uint32_t,hal_uart_rx_event_types_t);
void HAL_UART_ErrorCallback(hal_uart_handle_t *);
#define HAL_UART_IRQHandler(h) ((void)(h))
