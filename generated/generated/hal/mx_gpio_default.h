/**
  ******************************************************************************
  * @file           : mx_gpio_default.h
  * @brief          : Header for mx_gpio_default.c file.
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

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef MX_GPIO_DEFAULT_H
#define MX_GPIO_DEFAULT_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/
#include "stm32_hal.h"
#include "mx_def.h"

/* Exported types ------------------------------------------------------------*/
/* Exported constants --------------------------------------------------------*/
/******************************************************************************/
/* Exported defines for gpio_default in HAL layer                             */
/******************************************************************************/

/* Primary aliases for GPIO PA4 pin */
#define BTN1_PORT                                       HAL_GPIOA
#define BTN1_PIN                                        HAL_GPIO_PIN_4

/* Primary aliases for GPIO PA5 pin */
#define BTN2_PORT                                       HAL_GPIOA
#define BTN2_PIN                                        HAL_GPIO_PIN_5

/* Primary aliases for GPIO PA6 pin */
#define BTN3_PORT                                       HAL_GPIOA
#define BTN3_PIN                                        HAL_GPIO_PIN_6

/* Primary aliases for GPIO PA7 pin */
#define BTN4_PORT                                       HAL_GPIOA
#define BTN4_PIN                                        HAL_GPIO_PIN_7

/* Primary aliases for GPIO PA15(JTDI) pin */
#define BLE_RESET_PORT                                  HAL_GPIOA
#define BLE_RESET_PIN                                   HAL_GPIO_PIN_15
#define BLE_RESET_INIT_STATE                            HAL_GPIO_PIN_RESET
#define BLE_RESET_ACTIVE_STATE                          HAL_GPIO_PIN_SET
#define BLE_RESET_INACTIVE_STATE                        HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PB7 pin */
#define IN0_A_PORT                                      HAL_GPIOB
#define IN0_A_PIN                                       HAL_GPIO_PIN_7
#define IN0_A_INIT_STATE                                HAL_GPIO_PIN_RESET
#define IN0_A_ACTIVE_STATE                              HAL_GPIO_PIN_SET
#define IN0_A_INACTIVE_STATE                            HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PB8 pin */
#define IN1_A_PORT                                      HAL_GPIOB
#define IN1_A_PIN                                       HAL_GPIO_PIN_8
#define IN1_A_INIT_STATE                                HAL_GPIO_PIN_RESET
#define IN1_A_ACTIVE_STATE                              HAL_GPIO_PIN_SET
#define IN1_A_INACTIVE_STATE                            HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PB9 pin */
#define DEN_A_PORT                                      HAL_GPIOB
#define DEN_A_PIN                                       HAL_GPIO_PIN_9
#define DEN_A_INIT_STATE                                HAL_GPIO_PIN_RESET
#define DEN_A_ACTIVE_STATE                              HAL_GPIO_PIN_SET
#define DEN_A_INACTIVE_STATE                            HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PB10 pin */
#define ERR_LED_PORT                                    HAL_GPIOB
#define ERR_LED_PIN                                     HAL_GPIO_PIN_10
#define ERR_LED_INIT_STATE                              HAL_GPIO_PIN_RESET
#define ERR_LED_ACTIVE_STATE                            HAL_GPIO_PIN_SET
#define ERR_LED_INACTIVE_STATE                          HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PB14 pin */
#define CAN_STBY_PORT                                   HAL_GPIOB
#define CAN_STBY_PIN                                    HAL_GPIO_PIN_14
#define CAN_STBY_INIT_STATE                             HAL_GPIO_PIN_SET
#define CAN_STBY_ACTIVE_STATE                           HAL_GPIO_PIN_SET
#define CAN_STBY_INACTIVE_STATE                         HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PB15 pin */
#define DIAG_LED_PORT                                   HAL_GPIOB
#define DIAG_LED_PIN                                    HAL_GPIO_PIN_15
#define DIAG_LED_INIT_STATE                             HAL_GPIO_PIN_RESET
#define DIAG_LED_ACTIVE_STATE                           HAL_GPIO_PIN_SET
#define DIAG_LED_INACTIVE_STATE                         HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PC6 pin */
#define BLE_LED0_PORT                                   HAL_GPIOC
#define BLE_LED0_PIN                                    HAL_GPIO_PIN_6

/* Primary aliases for GPIO PC7 pin */
#define BLE1_LED_PORT                                   HAL_GPIOC
#define BLE1_LED_PIN                                    HAL_GPIO_PIN_7

/* Primary aliases for GPIO PC8 pin */
#define EE_WC_PORT                                      HAL_GPIOC
#define EE_WC_PIN                                       HAL_GPIO_PIN_8
#define EE_WC_INIT_STATE                                HAL_GPIO_PIN_SET
#define EE_WC_ACTIVE_STATE                              HAL_GPIO_PIN_SET
#define EE_WC_INACTIVE_STATE                            HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PC10 pin */
#define BLE_UART_EN_PORT                                HAL_GPIOC
#define BLE_UART_EN_PIN                                 HAL_GPIO_PIN_10
#define BLE_UART_EN_INIT_STATE                          HAL_GPIO_PIN_SET
#define BLE_UART_EN_ACTIVE_STATE                        HAL_GPIO_PIN_SET
#define BLE_UART_EN_INACTIVE_STATE                      HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PC11 pin */
#define BLE_MODE_0_PORT                                 HAL_GPIOC
#define BLE_MODE_0_PIN                                  HAL_GPIO_PIN_11
#define BLE_MODE_0_INIT_STATE                           HAL_GPIO_PIN_RESET
#define BLE_MODE_0_ACTIVE_STATE                         HAL_GPIO_PIN_SET
#define BLE_MODE_0_INACTIVE_STATE                       HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PC12 pin */
#define BLE_MODE_1_PORT                                 HAL_GPIOC
#define BLE_MODE_1_PIN                                  HAL_GPIO_PIN_12
#define BLE_MODE_1_INIT_STATE                           HAL_GPIO_PIN_RESET
#define BLE_MODE_1_ACTIVE_STATE                         HAL_GPIO_PIN_SET
#define BLE_MODE_1_INACTIVE_STATE                       HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PC13 pin */
#define IN1_B_PORT                                      HAL_GPIOC
#define IN1_B_PIN                                       HAL_GPIO_PIN_13
#define IN1_B_INIT_STATE                                HAL_GPIO_PIN_RESET
#define IN1_B_ACTIVE_STATE                              HAL_GPIO_PIN_SET
#define IN1_B_INACTIVE_STATE                            HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PC14-OSC32_IN(OSC32_IN) pin */
#define DEN_B_PORT                                      HAL_GPIOC
#define DEN_B_PIN                                       HAL_GPIO_PIN_14
#define DEN_B_INIT_STATE                                HAL_GPIO_PIN_RESET
#define DEN_B_ACTIVE_STATE                              HAL_GPIO_PIN_SET
#define DEN_B_INACTIVE_STATE                            HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PC15-OSC32_OUT(OSC32_OUT) pin */
#define DSEL_B_PORT                                     HAL_GPIOC
#define DSEL_B_PIN                                      HAL_GPIO_PIN_15
#define DSEL_B_INIT_STATE                               HAL_GPIO_PIN_RESET
#define DSEL_B_ACTIVE_STATE                             HAL_GPIO_PIN_SET
#define DSEL_B_INACTIVE_STATE                           HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PD2 pin */
#define DSEL_A_PORT                                     HAL_GPIOD
#define DSEL_A_PIN                                      HAL_GPIO_PIN_2
#define DSEL_A_INIT_STATE                               HAL_GPIO_PIN_RESET
#define DSEL_A_ACTIVE_STATE                             HAL_GPIO_PIN_SET
#define DSEL_A_INACTIVE_STATE                           HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PE2 pin */
#define IN0_B_PORT                                      HAL_GPIOE
#define IN0_B_PIN                                       HAL_GPIO_PIN_2
#define IN0_B_INIT_STATE                                HAL_GPIO_PIN_RESET
#define IN0_B_ACTIVE_STATE                              HAL_GPIO_PIN_SET
#define IN0_B_INACTIVE_STATE                            HAL_GPIO_PIN_RESET

/* Exported macros -----------------------------------------------------------*/
/* Exported variables --------------------------------------------------------*/
/* Exported functions ------------------------------------------------------- */
/******************************************************************************/
/* Exported functions for gpio_default in HAL layer                           */
/******************************************************************************/
/**
  * @brief mx_gpio_default init function
  * This function configures the hardware resources used in this example
  * @retval 0  GPIO group correctly initialized
  * @retval -1 Issue detected during GPIO group initialization
  */
system_status_t mx_gpio_default_init(void);

/**
  * @brief  De-initialize gpio_default instance.
  */
system_status_t mx_gpio_default_deinit(void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* MX_GPIO_DEFAULT_H */
