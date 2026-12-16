#pragma once
#include "stm32c5xx.h"
#define SystemCoreClock 144000000u
#define __get_PRIMASK() 0u
#define __disable_irq() ((void)0)
#define __set_PRIMASK(x) ((void)(x))
uint32_t HAL_GetTick(void);
