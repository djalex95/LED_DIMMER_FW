#pragma once
#include "FreeRTOS.h"
#include <stddef.h>
uint32_t xTaskGetTickCount(void);
void xTaskDelayUntil(TickType_t *,uint32_t);
void *xTaskCreateStatic(void (*)(void *),const char *,size_t,void *,unsigned,StackType_t *,StaticTask_t *);
