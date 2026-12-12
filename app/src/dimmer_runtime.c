/**
 * @file dimmer_runtime.c
 * @brief FreeRTOS control task: single owner of the dimmer state machine.
 *
 * Every DIMMER_CONTROL_TICK_MS the control task
 * - takes over faults reported by other tasks (dimmer_runtime_trip()),
 * - executes queued commands and answers them in the reply queue,
 * - retries the start restore every 100 ms,
 * - evaluates the buttons (PA4..PA7, active low),
 * - submits a settings snapshot when a save is due (with backoff on errors),
 * - drives the ERR LED (PB10) and the heartbeat/activity LED (PB15),
 * - publishes a copy of the channel state for other tasks.
 *
 * Output stage (bring-up guard): ON is answered with DIMMER_NOT_READY until
 * measurement and overcurrent protection are validated on hardware; OFF is real.
 * Debug builds: the console command "unlock" lifts the guard per channel until the
 * next reset; the console then supervises the IS reading of that channel.
 */
#include "dimmer_runtime.h"
#include "can_runtime.h"
#include "dimmer_storage.h"
#include "storage_service.h"
#include "debug_console.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "stm32c5xx.h"
#include <string.h>
/** @brief The only dimmer instance; accessed by the control task only. */
static dimmer controller;
/** @brief Copy of the channel states for other tasks (protected by a critical section). */
static dimmer_channel published[DIMMER_CHANNELS];
/** @brief Fault bits reported by other tasks, taken over by the control task. */
static volatile uint32_t pending_fault[DIMMER_CHANNELS];
/* Static RTOS objects (no heap): control task and the command/reply queues (16 entries each). */
static StaticTask_t control_tcb;
static StackType_t control_stack[1024];
static StaticQueue_t command_tcb, reply_tcb;
static uint8_t command_memory[16*sizeof(dimmer_command)], reply_memory[16*sizeof(dimmer_reply)];
static QueueHandle_t commands, replies;
#if defined(DIMMER_DEBUG_UART) && DIMMER_DEBUG_UART
/* Debug console (debug builds only): own small queues, so CAN never sees its replies. */
static StaticQueue_t debug_command_tcb, debug_reply_tcb;
static uint8_t debug_command_memory[4*sizeof(dimmer_command)], debug_reply_memory[4*sizeof(dimmer_reply)];
static QueueHandle_t debug_commands, debug_replies;
/* Channels unlocked by the debug console (bit i = channel i); RAM only, a reset locks again. */
static volatile uint32_t debug_unlocked;
#endif
/** @brief Number of control task cycles; read with the debugger to check the task runs. */
volatile uint32_t dimmer_control_cycles;
/** @brief Last result of the settings store (boot load or last save); drives the ERR LED. */
volatile store_result dimmer_storage_status=STORE_NOT_READY;
/** @brief Number of completed dimmer save operations (any result), for the debug console. */
volatile uint32_t dimmer_storage_saves;
/** @brief Switches all outputs off directly in the registers (PWM off, enables low). Safe in any context. */
static void all_off(void) {
    TIM8->BDTR &= ~TIM_BDTR_MOE; TIM8->CR1 &= ~TIM_CR1_CEN;
    GPIOB->BSRR=(uint32_t)((1u<<7)|(1u<<8)|(1u<<9))<<16;
    GPIOC->BSRR=(uint32_t)((1u<<13)|(1u<<14))<<16;
    GPIOE->BSRR=1u<<18;
}
/** @brief Unrecoverable error: outputs off, ERR and fault LED on, halt. */
static void fatal(void) {
    __disable_irq(); all_off(); GPIOC->BSRR=1u<<8; GPIOB->BSRR=1u<<10;
    for(;;) __WFI();
}
/* Bring-up guard: no measurement/protection driver is validated yet.
   Never claim that an ON command was physically applied. */
/**
 * @brief Hardware callback for the dimmer (::dimmer_apply).
 * @param ctx  Unused.
 * @param ch   Channel 0..3.
 * @param on   Requested state.
 * @param duty Level in 0.01 % (not used yet).
 * @return DIMMER_OK for OFF, DIMMER_NOT_READY for ON (bring-up guard).
 */
static dimmer_result apply_output(void *ctx, unsigned ch, bool on, uint16_t duty) {
    (void)ctx; (void)duty;
#if defined(DIMMER_DEBUG_UART) && DIMMER_DEBUG_UART
    if(on && ch<DIMMER_CHANNELS && ((debug_unlocked>>ch)&1u)) {
        /* K1 = IN1_A PB8 (DSEL_A high), K2 = IN0_A PB7 (DSEL_A low), K3 = IN1_B PC13 (DSEL_B high), K4 = IN0_B PE2 (DSEL_B low). */
        static GPIO_TypeDef *const in_port[DIMMER_CHANNELS]={GPIOB,GPIOB,GPIOC,GPIOE};
        static const unsigned in_pin[DIMMER_CHANNELS]={8u,7u,13u,2u};
        static const uint32_t enable[DIMMER_CHANNELS]={TIM_CCER_CC1E,TIM_CCER_CC2E,TIM_CCER_CC3E,TIM_CCER_CC4E};
        uint32_t ccr=(TIM8->ARR+1u)*(uint32_t)(duty>DIMMER_FULL_SCALE ? DIMMER_FULL_SCALE : duty)/DIMMER_FULL_SCALE;
        bool high=(ch%2u)==0u;
        taskENTER_CRITICAL();
        if(ch<2u) { GPIOD->BSRR=high ? 1u<<2 : 1u<<(2+16); GPIOB->BSRR=1u<<9; }
        else { GPIOC->BSRR=high ? 1u<<15 : 1u<<(15+16); GPIOC->BSRR=1u<<14; }
        switch(ch) { case 0: TIM8->CCR1=ccr; break; case 1: TIM8->CCR2=ccr; break; case 2: TIM8->CCR3=ccr; break; default: TIM8->CCR4=ccr; break; }
        TIM8->CCER|=enable[ch]; TIM8->BDTR|=TIM_BDTR_MOE; TIM8->CR1|=TIM_CR1_CEN;
        in_port[ch]->BSRR=1u<<in_pin[ch];
        taskEXIT_CRITICAL();
        return DIMMER_OK;
    }
#endif
    if(on) return DIMMER_NOT_READY;
    switch(ch) {
    case 0: GPIOB->BSRR=1u<<(8+16); TIM8->CCR1=0; break;
    case 1: GPIOB->BSRR=1u<<(7+16); TIM8->CCR2=0; break;
    case 2: GPIOC->BSRR=1u<<(13+16); TIM8->CCR3=0; break;
    case 3: GPIOE->BSRR=1u<<(2+16); TIM8->CCR4=0; break;
    default: return DIMMER_INVALID;
    }
    return DIMMER_OK;
}
/** @brief Executes one queued command on the dimmer. */
static dimmer_result execute(const dimmer_command *c, uint32_t now) {
    return c->kind==DIMMER_CMD_SET ? dimmer_set(&controller,c->channel,c->on,c->brightness,now)
        : c->kind==DIMMER_CMD_RESET_FAULT ? dimmer_reset_fault(&controller,c->channel)
        : c->kind==DIMMER_CMD_CONFIGURE ? dimmer_configure(&controller,c->channel,c->low_light,c->boot_max,now) : DIMMER_INVALID;
}
/**
 * @brief Control task (priority 4, period DIMMER_CONTROL_TICK_MS).
 *
 * Waits until the storage service delivered the stored dimmer settings, restores
 * them and then runs the control loop described in the file header.
 * @param arg Unused.
 */
static void control_task(void *arg) {
    (void)arg;
    settings_value boot;
    store_result status;
    do {
        status=storage_service_boot(SETTINGS_KEY_DIMMER,&boot);
        if(status==STORE_NOT_READY)vTaskDelay(pdMS_TO_TICKS(5));
    } while(status==STORE_NOT_READY);
    if(status==STORE_OK) {
        dimmer_snapshot initial;
        if(!dimmer_storage_decode(&boot,&initial) || !dimmer_restore(&controller,&initial))status=STORE_CORRUPT;
        else dimmer_restore_try(&controller,(uint32_t)(xTaskGetTickCount()*portTICK_PERIOD_MS));
    }
    dimmer_storage_status=status;
    uint32_t last_store_attempt=0,last_restore_try=0,store_backoff=1000u;
    TickType_t wake=xTaskGetTickCount();
    for(;;) {
        uint32_t now=(uint32_t)(xTaskGetTickCount()*portTICK_PERIOD_MS);
        for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
            taskENTER_CRITICAL(); uint32_t f=pending_fault[i]; pending_fault[i]=0; taskEXIT_CRITICAL();
            if(f) dimmer_trip(&controller,i,f,now);
        }
        /* Bounded work; leave queued requests untouched if replies cannot be delivered. */
        for(unsigned n=0;n<8 && uxQueueSpacesAvailable(replies);n++) {
            dimmer_command c; if(xQueueReceive(commands,&c,0)!=pdPASS) break;
            dimmer_result r=execute(&c,now);
            /* Publish first, so the reply consumer never reads state older than its result. */
            taskENTER_CRITICAL(); memcpy(published,controller.channels,sizeof published); taskEXIT_CRITICAL();
            dimmer_reply reply={c.request_id,c.channel,r};
            if(xQueueSend(replies,&reply,0)!=pdPASS) fatal();
        }
#if defined(DIMMER_DEBUG_UART) && DIMMER_DEBUG_UART
        /* One debug console command per cycle; its reply queue has room before it is taken. */
        if(uxQueueSpacesAvailable(debug_replies)) {
            dimmer_command c;
            if(xQueueReceive(debug_commands,&c,0)==pdPASS) {
                dimmer_result r=execute(&c,now);
                taskENTER_CRITICAL(); memcpy(published,controller.channels,sizeof published); taskEXIT_CRITICAL();
                dimmer_reply reply={c.request_id,c.channel,r};
                (void)xQueueSend(debug_replies,&reply,0);
            }
        }
#endif
        /* Restore retries until the output accepts it; user commands and trips cancel it. */
        if((uint32_t)(now-last_restore_try)>=100u){last_restore_try=now;dimmer_restore_try(&controller,now);}
        uint8_t mask=(uint8_t)((~GPIOA->IDR>>4)&15u);
        dimmer_buttons_poll(&controller,mask,now);
        storage_completion completion;
        if(storage_service_poll(SETTINGS_KEY_DIMMER,&completion)) {
            /* Together, so the debug console never sees a new status without its save count. */
            taskENTER_CRITICAL(); dimmer_storage_status=completion.result; dimmer_storage_saves++; taskEXIT_CRITICAL();
            if(completion.result==STORE_OK){dimmer_saved(&controller,completion.revision);store_backoff=1000u;}
            else if(store_backoff<60000u)store_backoff*=2u; /* limit EEPROM wear on persistent errors */
        }
        if(dimmer_save_due(&controller,now) && (uint32_t)(now-last_store_attempt)>=store_backoff) {
            dimmer_snapshot snapshot; settings_value value;
            dimmer_get_snapshot(&controller,&snapshot);last_store_attempt=now;
            if(dimmer_storage_encode(&snapshot,&value))(void)storage_service_submit(&value,snapshot.revision);
        }
        bool fault=can_runtime_error() || (dimmer_storage_status!=STORE_OK && dimmer_storage_status!=STORE_EMPTY && dimmer_storage_status!=STORE_NOT_FOUND);
        for(unsigned i=0;i<DIMMER_CHANNELS;i++) fault|=controller.channels[i].faults!=0;
        GPIOB->BSRR=fault ? 1u<<10 : 1u<<(10+16);
        GPIOB->BSRR=(((now%1000u)<100u) != (can_runtime_activity(now) && (now%100u)<50u)) ? 1u<<15 : 1u<<(15+16);
        taskENTER_CRITICAL(); memcpy(published,controller.channels,sizeof published); taskEXIT_CRITICAL();
        dimmer_control_cycles++;
        (void)xTaskDelayUntil(&wake,pdMS_TO_TICKS(DIMMER_CONTROL_TICK_MS));
    }
}
/* Public API: see dimmer_runtime.h. */
bool dimmer_runtime_submit(const dimmer_command *c) { return c && commands && xQueueSend(commands,c,0)==pdPASS; }
bool dimmer_runtime_reply(dimmer_reply *r) { return r && replies && xQueueReceive(replies,r,0)==pdPASS; }
void dimmer_runtime_trip(unsigned channel, uint32_t faults) {
    if(channel>=DIMMER_CHANNELS) return;
    taskENTER_CRITICAL(); pending_fault[channel]|=faults; taskEXIT_CRITICAL();
}
#if defined(DIMMER_DEBUG_UART) && DIMMER_DEBUG_UART
bool dimmer_runtime_debug_submit(const dimmer_command *c) { return c && debug_commands && xQueueSend(debug_commands,c,0)==pdPASS; }
bool dimmer_runtime_debug_reply(dimmer_reply *r) { return r && debug_replies && xQueueReceive(debug_replies,r,0)==pdPASS; }
bool dimmer_runtime_debug_unlock(unsigned ch) {
    if(ch>=DIMMER_CHANNELS) return false;
    taskENTER_CRITICAL(); debug_unlocked|=1u<<ch; taskEXIT_CRITICAL();
    return true;
}
uint32_t dimmer_runtime_debug_unlocked(void) { return debug_unlocked; }
#endif
void dimmer_runtime_get_state(dimmer_channel out[DIMMER_CHANNELS]) {
    if(!out) return;
    taskENTER_CRITICAL(); memcpy(out,published,sizeof published); taskEXIT_CRITICAL();
}
/* Order matters: outputs off first, then storage, queues, control task, CAN task, scheduler. */
void dimmer_runtime_start(void) {
    all_off(); dimmer_init(&controller,apply_output,0);
    if(!storage_service_start())fatal();
    memcpy(published,controller.channels,sizeof published);
    commands=xQueueCreateStatic(16,sizeof(dimmer_command),command_memory,&command_tcb);
    replies=xQueueCreateStatic(16,sizeof(dimmer_reply),reply_memory,&reply_tcb);
#if defined(DIMMER_DEBUG_UART) && DIMMER_DEBUG_UART
    debug_commands=xQueueCreateStatic(4,sizeof(dimmer_command),debug_command_memory,&debug_command_tcb);
    debug_replies=xQueueCreateStatic(4,sizeof(dimmer_reply),debug_reply_memory,&debug_reply_tcb);
    if(!debug_commands || !debug_replies) fatal();
#endif
    if(!commands || !replies || !xTaskCreateStatic(control_task,"DimmerControl",1024,0,4,control_stack,&control_tcb)) fatal();
    if(!can_runtime_start())fatal();
#if defined(DIMMER_DEBUG_UART) && DIMMER_DEBUG_UART
    (void)debug_console_start(); /* bring-up aid only: the device runs without it */
#endif
    vTaskStartScheduler(); fatal();
}
/** @brief FreeRTOS stack overflow hook: treated as fatal error. */
void vApplicationStackOverflowHook(TaskHandle_t task, char *name) { (void)task; (void)name; fatal(); }
