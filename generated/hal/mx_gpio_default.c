/**
  ******************************************************************************
  * @file           : mx_gpio_default.c
  * @brief          : gpio_default Peripheral initialization
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the mx_stm32c5xx_hal_drivers_license.md file
  * in the same directory as the generated code.
  * If no mx_stm32c5xx_hal_drivers_license.md file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */

/* Includes ------------------------------------------------------------------*/
#include "mx_gpio_default.h"

/* Exported types ------------------------------------------------------------*/
/* Exported constants --------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/
/* Private functions ---------------------------------------------------------*/
/* Exported variables by reference -------------------------------------------*/
static hal_exti_handle_t hEXTI8;
static hal_exti_handle_t hEXTI9;
static hal_exti_handle_t hEXTI13;
static hal_exti_handle_t hEXTI2;

/******************************************************************************/
/* Exported functions for GPIO in HAL layer                                   */
/******************************************************************************/
system_status_t mx_gpio_default_init(void)
{
  hal_gpio_config_t  gpio_config;

  HAL_RCC_GPIOA_EnableClock();

  HAL_RCC_GPIOB_EnableClock();

  HAL_RCC_GPIOC_EnableClock();

  HAL_RCC_GPIOD_EnableClock();

  /*
    GPIO pin labels :
    PA0   ---------> INA_LATCH_4
    PA1   ---------> INA_LATCH_3
    */
  /* Configure PA0, PA1 GPIO pins in output mode */
  gpio_config.mode            = HAL_GPIO_MODE_OUTPUT;
  gpio_config.speed           = HAL_GPIO_SPEED_FREQ_LOW;
  gpio_config.pull            = HAL_GPIO_PULL_NO;
  gpio_config.output_type     = HAL_GPIO_OUTPUT_OPENDRAIN;
  gpio_config.init_state      = HAL_GPIO_PIN_SET;
  if (HAL_GPIO_Init(HAL_GPIOA, INA_LATCH_4_PIN | INA_LATCH_3_PIN, &gpio_config) != HAL_OK)
  {
    return SYSTEM_PERIPHERAL_ERROR;
  }

  /*
    GPIO pin labels :
    PA5   ---------> BTN2
    PA6   ---------> BTN3
    PA7   ---------> BTN4
    */
  /* Configure PA5, PA6, PA7 GPIO pins in input mode */
  gpio_config.mode            = HAL_GPIO_MODE_INPUT;
  gpio_config.pull            = HAL_GPIO_PULL_NO;
  if (HAL_GPIO_Init(HAL_GPIOA, BTN2_PIN | BTN3_PIN | BTN4_PIN, &gpio_config) != HAL_OK)
  {
    return SYSTEM_PERIPHERAL_ERROR;
  }

  /*
    GPIO pin labels :
    PA15  ---------> BLE_RESET
    */
  /* Configure PA15 GPIO pin in output mode */
  gpio_config.mode            = HAL_GPIO_MODE_OUTPUT;
  gpio_config.speed           = HAL_GPIO_SPEED_FREQ_LOW;
  gpio_config.pull            = HAL_GPIO_PULL_NO;
  gpio_config.output_type     = HAL_GPIO_OUTPUT_OPENDRAIN;
  gpio_config.init_state      = BLE_RESET_INIT_STATE;
  if (HAL_GPIO_Init(BLE_RESET_PORT, BLE_RESET_PIN, &gpio_config) != HAL_OK)
  {
    return SYSTEM_PERIPHERAL_ERROR;
  }

  /*
    GPIO pin labels :
    PB0   ---------> INA_LATCH_1
    */
  /* Configure PB0 GPIO pin in output mode */
  gpio_config.mode            = HAL_GPIO_MODE_OUTPUT;
  gpio_config.speed           = HAL_GPIO_SPEED_FREQ_LOW;
  gpio_config.pull            = HAL_GPIO_PULL_NO;
  gpio_config.output_type     = HAL_GPIO_OUTPUT_OPENDRAIN;
  gpio_config.init_state      = INA_LATCH_1_INIT_STATE;
  if (HAL_GPIO_Init(INA_LATCH_1_PORT, INA_LATCH_1_PIN, &gpio_config) != HAL_OK)
  {
    return SYSTEM_PERIPHERAL_ERROR;
  }

  /*
    GPIO pin labels :
    PB7   ---------> BTN1
    PB8   ---------> OC_ALERT_1
    PB9   ---------> OC_ALERT_2
    */
  /* Configure PB7, PB8, PB9 GPIO pins in input mode */
  gpio_config.mode            = HAL_GPIO_MODE_INPUT;
  gpio_config.pull            = HAL_GPIO_PULL_NO;
  if (HAL_GPIO_Init(HAL_GPIOB, BTN1_PIN | OC_ALERT_1_PIN | OC_ALERT_2_PIN, &gpio_config) != HAL_OK)
  {
    return SYSTEM_PERIPHERAL_ERROR;
  }

  hal_exti_config_t exti_config;

  /* Initialize the EXTI for line 8 */
  HAL_EXTI_Init(&hEXTI8, HAL_EXTI_LINE_8);

  /* Set the trigger as FALLING for the GPIOB */
  exti_config.trigger   = HAL_EXTI_TRIGGER_FALLING;
  exti_config.gpio_port = HAL_EXTI_GPIOB;
  HAL_EXTI_SetConfig(&hEXTI8, &exti_config);

  /* Enable the INTERRUPT mode */
  HAL_EXTI_Enable(&hEXTI8, HAL_EXTI_MODE_INTERRUPT);

  /* Set line 8 Interrupt priority */
  HAL_CORTEX_NVIC_SetPriority(EXTI8_IRQn, HAL_CORTEX_NVIC_PREEMP_PRIORITY_0, HAL_CORTEX_NVIC_SUB_PRIORITY_0);
  HAL_CORTEX_NVIC_EnableIRQ(EXTI8_IRQn);

  /* Initialize the EXTI for line 9 */
  HAL_EXTI_Init(&hEXTI9, HAL_EXTI_LINE_9);

  /* Set the trigger as FALLING for the GPIOB */
  exti_config.trigger   = HAL_EXTI_TRIGGER_FALLING;
  exti_config.gpio_port = HAL_EXTI_GPIOB;
  HAL_EXTI_SetConfig(&hEXTI9, &exti_config);

  /* Enable the INTERRUPT mode */
  HAL_EXTI_Enable(&hEXTI9, HAL_EXTI_MODE_INTERRUPT);

  /* Set line 9 Interrupt priority */
  HAL_CORTEX_NVIC_SetPriority(EXTI9_IRQn, HAL_CORTEX_NVIC_PREEMP_PRIORITY_0, HAL_CORTEX_NVIC_SUB_PRIORITY_0);
  HAL_CORTEX_NVIC_EnableIRQ(EXTI9_IRQn);

  /*
    GPIO pin labels :
    PB10  ---------> ERR_LED
    PB15  ---------> DIAG_LED
    */
  /* Configure PB10, PB15 GPIO pins in output mode */
  gpio_config.mode            = HAL_GPIO_MODE_OUTPUT;
  gpio_config.speed           = HAL_GPIO_SPEED_FREQ_LOW;
  gpio_config.pull            = HAL_GPIO_PULL_NO;
  gpio_config.output_type     = HAL_GPIO_OUTPUT_PUSHPULL;
  gpio_config.init_state      = HAL_GPIO_PIN_RESET;
  if (HAL_GPIO_Init(HAL_GPIOB, ERR_LED_PIN | DIAG_LED_PIN, &gpio_config) != HAL_OK)
  {
    return SYSTEM_PERIPHERAL_ERROR;
  }

  /*
    GPIO pin labels :
    PB14  ---------> CAN_STBY
    */
  /* Configure PB14 GPIO pin in output mode */
  gpio_config.mode            = HAL_GPIO_MODE_OUTPUT;
  gpio_config.speed           = HAL_GPIO_SPEED_FREQ_LOW;
  gpio_config.pull            = HAL_GPIO_PULL_NO;
  gpio_config.output_type     = HAL_GPIO_OUTPUT_PUSHPULL;
  gpio_config.init_state      = CAN_STBY_INIT_STATE;
  if (HAL_GPIO_Init(CAN_STBY_PORT, CAN_STBY_PIN, &gpio_config) != HAL_OK)
  {
    return SYSTEM_PERIPHERAL_ERROR;
  }

  /*
    GPIO pin labels :
    PC4   ---------> BTN_LOCAL
    PC6   ---------> BLE_LED0
    PC7   ---------> BLE1_LED
    PC13  ---------> OC_ALERT_3
    */
  /* Configure PC4, PC6, PC7, PC13 GPIO pins in input mode */
  gpio_config.mode            = HAL_GPIO_MODE_INPUT;
  gpio_config.pull            = HAL_GPIO_PULL_NO;
  if (HAL_GPIO_Init(HAL_GPIOC, BTN_LOCAL_PIN | BLE_LED0_PIN | BLE1_LED_PIN | OC_ALERT_3_PIN, &gpio_config) != HAL_OK)
  {
    return SYSTEM_PERIPHERAL_ERROR;
  }

  /* Initialize the EXTI for line 13 */
  HAL_EXTI_Init(&hEXTI13, HAL_EXTI_LINE_13);

  /* Set the trigger as FALLING for the GPIOC */
  exti_config.trigger   = HAL_EXTI_TRIGGER_FALLING;
  exti_config.gpio_port = HAL_EXTI_GPIOC;
  HAL_EXTI_SetConfig(&hEXTI13, &exti_config);

  /* Enable the INTERRUPT mode */
  HAL_EXTI_Enable(&hEXTI13, HAL_EXTI_MODE_INTERRUPT);

  /* Set line 13 Interrupt priority */
  HAL_CORTEX_NVIC_SetPriority(EXTI13_IRQn, HAL_CORTEX_NVIC_PREEMP_PRIORITY_0, HAL_CORTEX_NVIC_SUB_PRIORITY_0);
  HAL_CORTEX_NVIC_EnableIRQ(EXTI13_IRQn);

  /*
    GPIO pin labels :
    PC5   ---------> INA_LATCH_2
    */
  /* Configure PC5 GPIO pin in output mode */
  gpio_config.mode            = HAL_GPIO_MODE_OUTPUT;
  gpio_config.speed           = HAL_GPIO_SPEED_FREQ_LOW;
  gpio_config.pull            = HAL_GPIO_PULL_NO;
  gpio_config.output_type     = HAL_GPIO_OUTPUT_OPENDRAIN;
  gpio_config.init_state      = INA_LATCH_2_INIT_STATE;
  if (HAL_GPIO_Init(INA_LATCH_2_PORT, INA_LATCH_2_PIN, &gpio_config) != HAL_OK)
  {
    return SYSTEM_PERIPHERAL_ERROR;
  }

  /*
    GPIO pin labels :
    PC8   ---------> EE_WC
    PC10  ---------> BLE_UART_EN
    */
  /* Configure PC8, PC10 GPIO pins in output mode */
  gpio_config.mode            = HAL_GPIO_MODE_OUTPUT;
  gpio_config.speed           = HAL_GPIO_SPEED_FREQ_LOW;
  gpio_config.pull            = HAL_GPIO_PULL_NO;
  gpio_config.output_type     = HAL_GPIO_OUTPUT_PUSHPULL;
  gpio_config.init_state      = HAL_GPIO_PIN_SET;
  if (HAL_GPIO_Init(HAL_GPIOC, EE_WC_PIN | BLE_UART_EN_PIN, &gpio_config) != HAL_OK)
  {
    return SYSTEM_PERIPHERAL_ERROR;
  }

  /*
    GPIO pin labels :
    PC11  ---------> BLE_MODE_0
    PC12  ---------> BLE_MODE_1
    */
  /* Configure PC11, PC12 GPIO pins in output mode */
  gpio_config.mode            = HAL_GPIO_MODE_OUTPUT;
  gpio_config.speed           = HAL_GPIO_SPEED_FREQ_LOW;
  gpio_config.pull            = HAL_GPIO_PULL_NO;
  gpio_config.output_type     = HAL_GPIO_OUTPUT_PUSHPULL;
  gpio_config.init_state      = HAL_GPIO_PIN_RESET;
  if (HAL_GPIO_Init(HAL_GPIOC, BLE_MODE_0_PIN | BLE_MODE_1_PIN, &gpio_config) != HAL_OK)
  {
    return SYSTEM_PERIPHERAL_ERROR;
  }

  /*
    GPIO pin labels :
    PD2   ---------> OC_ALERT_4
    */
  /* Configure PD2 GPIO pin in input mode */
  gpio_config.mode            = HAL_GPIO_MODE_INPUT;
  gpio_config.pull            = HAL_GPIO_PULL_NO;
  if (HAL_GPIO_Init(OC_ALERT_4_PORT, OC_ALERT_4_PIN, &gpio_config) != HAL_OK)
  {
    return SYSTEM_PERIPHERAL_ERROR;
  }

  /* Initialize the EXTI for line 2 */
  HAL_EXTI_Init(&hEXTI2, HAL_EXTI_LINE_2);

  /* Set the trigger as FALLING for the GPIOD */
  exti_config.trigger   = HAL_EXTI_TRIGGER_FALLING;
  exti_config.gpio_port = HAL_EXTI_GPIOD;
  HAL_EXTI_SetConfig(&hEXTI2, &exti_config);

  /* Enable the INTERRUPT mode */
  HAL_EXTI_Enable(&hEXTI2, HAL_EXTI_MODE_INTERRUPT);

  /* Set line 2 Interrupt priority */
  HAL_CORTEX_NVIC_SetPriority(EXTI2_IRQn, HAL_CORTEX_NVIC_PREEMP_PRIORITY_0, HAL_CORTEX_NVIC_SUB_PRIORITY_0);
  HAL_CORTEX_NVIC_EnableIRQ(EXTI2_IRQn);

  return SYSTEM_OK;
}

system_status_t mx_gpio_default_deinit(void)
{
  /* De-initialize the EXTI for GPIOB line8 */
  HAL_EXTI_DeInit(&hEXTI8);

  /* set line 8 Interrupt priority */
  HAL_CORTEX_NVIC_DisableIRQ(EXTI8_IRQn);
  /* De-initialize the EXTI for GPIOB line9 */
  HAL_EXTI_DeInit(&hEXTI9);

  /* set line 9 Interrupt priority */
  HAL_CORTEX_NVIC_DisableIRQ(EXTI9_IRQn);

  /* De-initialize the EXTI for GPIOC line13 */
  HAL_EXTI_DeInit(&hEXTI13);

  /* set line 13 Interrupt priority */
  HAL_CORTEX_NVIC_DisableIRQ(EXTI13_IRQn);

  /* De-initialize the EXTI for GPIOD line2 */
  HAL_EXTI_DeInit(&hEXTI2);

  /* set line 2 Interrupt priority */
  HAL_CORTEX_NVIC_DisableIRQ(EXTI2_IRQn);

  /* De-initialize pins of GPIOA port */
  HAL_GPIO_DeInit(HAL_GPIOA, INA_LATCH_4_PIN | INA_LATCH_3_PIN | BTN2_PIN | BTN3_PIN | BTN4_PIN | BLE_RESET_PIN);

  /* De-initialize pins of GPIOB port */
  HAL_GPIO_DeInit(HAL_GPIOB, INA_LATCH_1_PIN | BTN1_PIN | OC_ALERT_1_PIN | OC_ALERT_2_PIN | ERR_LED_PIN | CAN_STBY_PIN | DIAG_LED_PIN);

  /* De-initialize pins of GPIOC port */
  HAL_GPIO_DeInit(HAL_GPIOC, BTN_LOCAL_PIN | INA_LATCH_2_PIN | BLE_LED0_PIN | BLE1_LED_PIN | EE_WC_PIN | BLE_UART_EN_PIN | BLE_MODE_0_PIN | BLE_MODE_1_PIN | OC_ALERT_3_PIN);

  /* De-initialize pins of GPIOD port */
  HAL_GPIO_DeInit(OC_ALERT_4_PORT, OC_ALERT_4_PIN);

  return SYSTEM_OK;
}

hal_exti_handle_t *mx_gpio_default_exti8_gethandle(void)
{
  return &hEXTI8;
}

hal_exti_handle_t *mx_gpio_default_exti9_gethandle(void)
{
  return &hEXTI9;
}

hal_exti_handle_t *mx_gpio_default_exti13_gethandle(void)
{
  return &hEXTI13;
}

hal_exti_handle_t *mx_gpio_default_exti2_gethandle(void)
{
  return &hEXTI2;
}

/******************************************************************************/
/*                            EXTI Line8 interrupt                            */
/******************************************************************************/
void EXTI8_IRQHandler(void)
{
  HAL_EXTI_IRQHandler(&hEXTI8);
}

/******************************************************************************/
/*                            EXTI Line9 interrupt                            */
/******************************************************************************/
void EXTI9_IRQHandler(void)
{
  HAL_EXTI_IRQHandler(&hEXTI9);
}

/******************************************************************************/
/*                           EXTI Line13 interrupt                            */
/******************************************************************************/
void EXTI13_IRQHandler(void)
{
  HAL_EXTI_IRQHandler(&hEXTI13);
}

/******************************************************************************/
/*                            EXTI Line2 interrupt                            */
/******************************************************************************/
void EXTI2_IRQHandler(void)
{
  HAL_EXTI_IRQHandler(&hEXTI2);
}
