#pragma once
typedef struct { unsigned CR1; } fake_usart;
extern fake_usart peripheral;
extern unsigned irq;
#define USART2 (&peripheral)
#define USART_CR1_RXNEIE_RXFNEIE 32u
#define NVIC_SetPriority(n,p) ((void)0)
#define NVIC_EnableIRQ(n) (irq=1u)
#define NVIC_GetEnableIRQ(n) (irq)
