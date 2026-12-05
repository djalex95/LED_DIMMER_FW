#include "boot_image.h"
#include "stm32c5xx.h"
#include <string.h>
__attribute__((used)) const uint32_t dimmer_bootloader_version=BOOT_VERSION;
volatile uint32_t dimmer_boot_state; /* 1 validating, 2 recovery (transport not yet connected), 3 jumping, 4 CPU fault */
static void output(GPIO_TypeDef *p,unsigned pin,bool high){
    p->BSRR=1u<<(pin+(high?0:16));p->MODER=(p->MODER&~(3u<<(pin*2)))|(1u<<(pin*2));
}
static void safe_outputs(void){
    RCC->AHB2ENR|=RCC_AHB2ENR_GPIOAEN|RCC_AHB2ENR_GPIOBEN|RCC_AHB2ENR_GPIOCEN|RCC_AHB2ENR_GPIOEEN;
    (void)RCC->AHB2ENR;__DSB();
    /* TIM8 PWM gates (PB3..PB6) driven LOW: PB4 resets as NJTRST with pull-up. */
    output(GPIOB,3,false);output(GPIOB,4,false);output(GPIOB,5,false);output(GPIOB,6,false);
    output(GPIOB,7,false);output(GPIOB,8,false);output(GPIOB,9,false);
    output(GPIOC,13,false);output(GPIOC,14,false);output(GPIOE,2,false);
    output(GPIOB,14,true);output(GPIOC,8,true); /* CAN standby, EEPROM WP */
    GPIOA->OTYPER|=1u<<15;output(GPIOA,15,false); /* BLE reset, open drain */
}
static bool read_flash(void *ctx,uint32_t address,void *out,size_t count){
    (void)ctx;if(address<BOOT_META_BASE || address>BOOT_FLASH_END || count>BOOT_FLASH_END-address)return false;
    memcpy(out,(const void *)address,count);return true;
}
__attribute__((naked,noreturn)) static void jump_to_app(uint32_t sp __attribute__((unused)),uint32_t pc __attribute__((unused))){
    __asm volatile("movs r2, #0\nmsr control, r2\nmsr basepri, r2\nmsr faultmask, r2\n"
                   "msr msplim, r2\nmsr psplim, r2\nmsr psp, r0\nmsr msp, r0\n"
                   "dsb\nisb\ncpsie i\nbx r1\n");
}
void NMI_Handler(void){safe_outputs();dimmer_boot_state=4;for(;;)__WFI();}
void HardFault_Handler(void){safe_outputs();dimmer_boot_state=4;for(;;)__WFI();}
int main(void){
    safe_outputs();dimmer_boot_state=1;
    boot_io io={NULL,read_flash,NULL,NULL};
    /* Boot only directly after hardware reset, before HAL/RTOS/peripheral setup.
       BTN4 held LOW forces recovery. No cached RAM request or application dependency. */
    /* Input with internal pull-up (harmless beside an external one), then settle and
       require 8 consistent LOW samples: a floating or slow pin never forces recovery. */
    GPIOA->PUPDR=(GPIOA->PUPDR&~(3u<<(7*2)))|(1u<<(7*2));
    GPIOA->MODER&=~(3u<<(7*2));
    for(volatile uint32_t settle=0;settle<20000u;settle++){}
    unsigned low=0;
    for(unsigned i=0;i<8u;i++){
        if(!(GPIOA->IDR&(1u<<7)))low++;
        for(volatile uint32_t gap=0;gap<2000u;gap++){}
    }
    bool recovery=low==8u;
    if(*(volatile uint16_t *)FLASHSIZE_BASE==512u && !(FLASH->OPTSR_CUR&FLASH_OPTSR_CUR_SWAP_BANK) &&
       !recovery && boot_image_valid(&io,NULL)){
        __disable_irq();SysTick->CTRL=0;SysTick->LOAD=0;SysTick->VAL=0;
        for(unsigned i=0;i<sizeof NVIC->ICER/sizeof NVIC->ICER[0];i++){NVIC->ICER[i]=0xffffffffu;NVIC->ICPR[i]=0xffffffffu;}
        SCB->ICSR=SCB_ICSR_PENDSTCLR_Msk|SCB_ICSR_PENDSVCLR_Msk;
        SCB->VTOR=BOOT_APP_BASE;__DSB();__ISB();dimmer_boot_state=3;
        jump_to_app(*(volatile uint32_t *)BOOT_APP_BASE,*(volatile uint32_t *)(BOOT_APP_BASE+4));
    }
    /* Intentional review-stage recovery hold. Never fall through into an invalid image.
       CAN/Proteus recovery transports and real flash backend are the next integration. */
    dimmer_boot_state=2;output(GPIOB,10,true);for(;;)__WFI();
}

/* CMSIS __cmsis_start already copied .data and cleared .bss. No constructors,
   heap, stdio or operating-system calls are used by this boot-stage binary. */
__attribute__((noreturn)) void _start(void){(void)main();for(;;)__WFI();}
