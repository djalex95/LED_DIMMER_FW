#pragma once
extern struct fake_cycles { unsigned CTRL,CYCCNT,DEMCR; } cycles;
#define DWT (&cycles)
#define DCB (&cycles)
#define DCB_DEMCR_TRCENA_Msk 1u
#define DWT_CTRL_CYCCNTENA_Msk 1u
#define DWT_CTRL_NOCYCCNT_Msk 2u
#include <stdint.h>
typedef struct { uint32_t BSRR,ODR; } GPIO_TypeDef;
extern GPIO_TypeDef ports[4];
#define GPIOB (&ports[0])
#define GPIOC (&ports[1])
#define GPIOD (&ports[2])
#define GPIOE (&ports[3])
typedef struct {
    uint32_t CNT,PSC,ARR,CCR1,CCR2,CCR3,CCR4,CCER,CR1,BDTR,CCMR1,CCMR2,EGR,SR,DIER;
} fake_timer;
extern fake_timer timer;
#define TIM8 (&timer)
#define TIM_SR_UIF 1u
#define TIM_CR1_CEN 1u
#define TIM_CR1_ARPE 128u
#define TIM_CCER_CC1E 1u
#define TIM_CCER_CC2E 16u
#define TIM_CCER_CC3E 256u
#define TIM_CCER_CC4E 4096u
#define TIM_BDTR_MOE 32768u
#define TIM_EGR_UG 1u
#define TIM_DIER_UIE 1u
#define TIM_CCMR1_OC1PE 8u
#define TIM_CCMR1_OC2PE 2048u
#define TIM_CCMR2_OC3PE 8u
#define TIM_CCMR2_OC4PE 2048u
#define TIM_CCMR1_OC1M 112u
#define TIM_CCMR1_OC2M 28672u
#define TIM_CCMR2_OC3M 112u
#define TIM_CCMR2_OC4M 28672u
#define TIM_CCMR1_OC1M_Pos 4u
#define TIM_CCMR1_OC2M_Pos 12u
#define TIM_CCMR2_OC3M_Pos 4u
#define TIM_CCMR2_OC4M_Pos 12u
#define NVIC_SetPriority(irq,p) ((void)0)
#define NVIC_EnableIRQ(irq) ((void)0)
