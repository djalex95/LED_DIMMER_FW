#pragma once
#include <stdint.h>
typedef struct { uint32_t ISR; } hal_adc_handle_t;
extern hal_adc_handle_t fake_adc;
#define ADC1 (&fake_adc)
#define ADC_ISR_EOC 1u
#define ADC_ISR_EOS 2u
#define ADC_ISR_OVR 4u
#define HAL_OK 0
#define mx_adc1_gethandle() ADC1
#define HAL_ADC_Calibrate(a) 0
#define HAL_ADC_Start(a) HAL_OK
#define HAL_ADC_REG_StopConv(a) HAL_OK
#define HAL_ADC_REG_PollForConv(a,ms) HAL_OK
int HAL_ADC_REG_StartConv(hal_adc_handle_t *);
uint16_t HAL_ADC_REG_ReadConversionData(hal_adc_handle_t *);
