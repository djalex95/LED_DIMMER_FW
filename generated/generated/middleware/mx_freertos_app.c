/**
  ******************************************************************************
  * @file           : mx_freertos_app.c
  * @brief          : FreeRTOS initialization
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the mx_freertos_license.md file
  * in the same directory as the generated code.
  * If no mx_freertos_license.md file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* Includes ------------------------------------------------------------------*/
#include "mx_freertos_app.h"

/* Private define ------------------------------------------------------------*/
#define CanTask_stack_size  1024U
#define BleTask_stack_size  768U
#define ControlTask_stack_size  512U
/* Private typedef -----------------------------------------------------------*/
static StaticTask_t CanTaskTCB;
static StaticTask_t BleTaskTCB;
static StaticTask_t ControlTaskTCB;
/* Private macro -------------------------------------------------------------*/
/* Private variables ---------------------------------------------------------*/
static StackType_t CanTaskStack[CanTask_stack_size];
static StackType_t BleTaskStack[BleTask_stack_size];
static StackType_t ControlTaskStack[ControlTask_stack_size];
/*-------------------- Tasks definition --------------------------------------*/
/* Definitions for CanTask */
static TaskHandle_t CanTask_Handle;
/* Definitions for BleTask */
static TaskHandle_t BleTask_Handle;
/* Definitions for ControlTask */
static TaskHandle_t ControlTask_Handle;

/* Private functions prototype -----------------------------------------------*/
/* Tasks entry function ------------------------------------------------------*/
static void CanTaskEntry(void *pvParameters);
static void BleTaskEntry(void *pvParameters);
static void ControlTaskEntry(void *pvParameters);

/**
  * @brief Initializes FreeRTOS kernel objects.
  * @param None
  * @retval int32_t Returns 0 on success, -1 on failure.
  */
int32_t app_synctasks_init (void)
{
  /* CanTask creation-------------------------------------*/
  CanTask_Handle = xTaskCreateStatic(CanTaskEntry, "CanTask", CanTask_stack_size,
                                          (void*) NULL, 3, CanTaskStack, &CanTaskTCB);

  if (CanTask_Handle == NULL)
  {
      return -1;
  }

  /* BleTask creation-------------------------------------*/
  BleTask_Handle = xTaskCreateStatic(BleTaskEntry, "BleTask", BleTask_stack_size,
                                          (void*) NULL, 2, BleTaskStack, &BleTaskTCB);

  if (BleTask_Handle == NULL)
  {
      return -1;
  }

  /* ControlTask creation-------------------------------------*/
  ControlTask_Handle = xTaskCreateStatic(ControlTaskEntry, "ControlTask", ControlTask_stack_size,
                                          (void*) NULL, 4, ControlTaskStack, &ControlTaskTCB);

  if (ControlTask_Handle == NULL)
  {
      return -1;
  }

  return 0;
}

/* Tasks entry function ------------------------------------------------------*/
/**
  * @brief Function implementing the CanTask thread.
  * @param pvParameters: A pointer to the parameters passed to the task.
  * @retval None
  */
static void CanTaskEntry(void *pvParameters)
{
  ( void ) pvParameters;

  for(;;)
  {
    /* Infinite loop executing CanTask functionality. */
  }
}

/**
  * @brief Function implementing the BleTask thread.
  * @param pvParameters: A pointer to the parameters passed to the task.
  * @retval None
  */
static void BleTaskEntry(void *pvParameters)
{
  ( void ) pvParameters;

  for(;;)
  {
    /* Infinite loop executing BleTask functionality. */
  }
}

/**
  * @brief Function implementing the ControlTask thread.
  * @param pvParameters: A pointer to the parameters passed to the task.
  * @retval None
  */
static void ControlTaskEntry(void *pvParameters)
{
  ( void ) pvParameters;

  for(;;)
  {
    /* Infinite loop executing ControlTask functionality. */
  }
}

/**
  * @brief Function for the application Stack Overflow Hook.
  * @param xTask: Handle of the task that overflowed its stack.
  * @param pcTaskName: Name of the task that overflowed its stack.
  * @retval None
  */
void vApplicationStackOverflowHook (TaskHandle_t xTask, char * pcTaskName)
{
  /* If configCHECK_FOR_STACK_OVERFLOW is set to either 1 or 2 then this
  function will automatically get called if a task overflows its stack. */
  ( void ) xTask;
  ( void ) pcTaskName;

  for( ;; );
}

