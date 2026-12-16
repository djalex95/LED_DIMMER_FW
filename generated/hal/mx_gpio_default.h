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

/* Primary aliases for GPIO PA0 pin */
#define INA_LATCH_4_PORT                                HAL_GPIOA
#define INA_LATCH_4_PIN                                 HAL_GPIO_PIN_0
#define INA_LATCH_4_INIT_STATE                          HAL_GPIO_PIN_SET
#define INA_LATCH_4_ACTIVE_STATE                        HAL_GPIO_PIN_SET
#define INA_LATCH_4_INACTIVE_STATE                      HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PA1 pin */
#define INA_LATCH_3_PORT                                HAL_GPIOA
#define INA_LATCH_3_PIN                                 HAL_GPIO_PIN_1
#define INA_LATCH_3_INIT_STATE                          HAL_GPIO_PIN_SET
#define INA_LATCH_3_ACTIVE_STATE                        HAL_GPIO_PIN_SET
#define INA_LATCH_3_INACTIVE_STATE                      HAL_GPIO_PIN_RESET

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

/* Primary aliases for GPIO PB0 pin */
#define INA_LATCH_1_PORT                                HAL_GPIOB
#define INA_LATCH_1_PIN                                 HAL_GPIO_PIN_0
#define INA_LATCH_1_INIT_STATE                          HAL_GPIO_PIN_SET
#define INA_LATCH_1_ACTIVE_STATE                        HAL_GPIO_PIN_SET
#define INA_LATCH_1_INACTIVE_STATE                      HAL_GPIO_PIN_RESET

/* Primary aliases for GPIO PB7 pin */
#define BTN1_PORT                                       HAL_GPIOB
#define BTN1_PIN                                        HAL_GPIO_PIN_7

/* Primary aliases for GPIO PB8 pin */
#define OC_ALERT_1_PORT                                 HAL_GPIOB
#define OC_ALERT_1_PIN                                  HAL_GPIO_PIN_8

/* Primary aliases for GPIO PB9 pin */
#define OC_ALERT_2_PORT                                 HAL_GPIOB
#define OC_ALERT_2_PIN                                  HAL_GPIO_PIN_9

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

/* Primary aliases for GPIO PC4 pin */
#define BTN_LOCAL_PORT                                  HAL_GPIOC
#define BTN_LOCAL_PIN                                   HAL_GPIO_PIN_4

/* Primary aliases for GPIO PC5 pin */
#define INA_LATCH_2_PORT                                HAL_GPIOC
#define INA_LATCH_2_PIN                                 HAL_GPIO_PIN_5
#define INA_LATCH_2_INIT_STATE                          HAL_GPIO_PIN_SET
#define INA_LATCH_2_ACTIVE_STATE                        HAL_GPIO_PIN_SET
#define INA_LATCH_2_INACTIVE_STATE                      HAL_GPIO_PIN_RESET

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
#define OC_ALERT_3_PORT                                 HAL_GPIOC
#define OC_ALERT_3_PIN                                  HAL_GPIO_PIN_13

/* Primary aliases for GPIO PD2 pin */
#define OC_ALERT_4_PORT                                 HAL_GPIOD
#define OC_ALERT_4_PIN                                  HAL_GPIO_PIN_2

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

/**
  * @brief  Get the EXTI8 object.
  * @retval Pointer on the EXTI8 Handle
  */
hal_exti_handle_t *mx_gpio_default_exti8_gethandle(void);

/**
  * @brief  Get the EXTI9 object.
  * @retval Pointer on the EXTI9 Handle
  */
hal_exti_handle_t *mx_gpio_default_exti9_gethandle(void);

/**
  * @brief  Get the EXTI13 object.
  * @retval Pointer on the EXTI13 Handle
  */
hal_exti_handle_t *mx_gpio_default_exti13_gethandle(void);

/**
  * @brief  Get the EXTI2 object.
  * @retval Pointer on the EXTI2 Handle
  */
hal_exti_handle_t *mx_gpio_default_exti2_gethandle(void);

/******************************************************************************/
/*                            EXTI Line8 interrupt                            */
/******************************************************************************/
void EXTI8_IRQHandler(void);

/******************************************************************************/
/*                            EXTI Line9 interrupt                            */
/******************************************************************************/
void EXTI9_IRQHandler(void);

/******************************************************************************/
/*                           EXTI Line13 interrupt                            */
/******************************************************************************/
void EXTI13_IRQHandler(void);

/******************************************************************************/
/*                            EXTI Line2 interrupt                            */
/******************************************************************************/
void EXTI2_IRQHandler(void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* MX_GPIO_DEFAULT_H */
