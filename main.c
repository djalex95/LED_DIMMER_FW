/**
  ******************************************************************************
  * file           : main.c
  * brief          : Main program body
  *                  Calls target system initialization then loop in main.
  ******************************************************************************
  *
  * Copyright (c) 2025 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "dimmer_runtime.h"

/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/
/* Private macro -------------------------------------------------------------*/
/* Private variables ---------------------------------------------------------*/
/* Private functions prototype -----------------------------------------------*/

/**
  * brief:  The application entry point.
  * retval: none but we specify int to comply with C99 standard
  */
#include "stm32c5xx.h"
#include "board_otp.h"
#include "pin_crypto.h"
#include "ble_security.h"
volatile uint32_t dimmer_otp_revision;
uint32_t dimmer_factory_pin;

int main(void)
{
  dimmer_otp_revision = board_identity(&dimmer_factory_pin);
  if (dimmer_otp_revision && dimmer_otp_revision != OTP_DIMMER_REV)
    for (;;) __WFI();
  /** System Init: this code placed in targets folder initializes your system.
    * It calls the initialization (and sets the initial configuration) of the peripherals.
    * You can use STM32CubeMX to generate and call this code or not in this project.
    * It also contains the HAL initialization and the initial clock configuration.
    */
  if (SCB->VTOR == 0x08012000u) {
    pin_mail mail=*PIN_MAILBOX;
    pin_wipe((void *)PIN_MAILBOX,sizeof mail);
    if(mail.state==PIN_READY) {
      if((SBS->HDPLSR & SBS_HDPLSR_HDPL)!=0x6fu) for (;;) __WFI();
      ble_security_init(mail.kek);
      if(mail.factory!=UINT32_MAX) dimmer_factory_pin=mail.factory;
    } else if(mail.state!=PIN_EMPTY) for (;;) __WFI();
    pin_wipe(&mail,sizeof mail);
  }
  if (mx_system_init() != SYSTEM_OK)
  {
    return (-1);
  }
  else
  {
    /*
      * You can start your application code here
      */
    dimmer_runtime_start();
  }
} /* end main */

