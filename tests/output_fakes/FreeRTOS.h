#pragma once
#include <stdint.h>
typedef uint32_t StaticTask_t, StackType_t, TickType_t;
#define taskENTER_CRITICAL() ((void)0)
#define taskEXIT_CRITICAL() ((void)0)
#define portTICK_PERIOD_MS 1u
#define pdMS_TO_TICKS(t) (t)
#define vTaskSuspendAll() ((void)0)
#define xTaskResumeAll() 0
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY 15u
