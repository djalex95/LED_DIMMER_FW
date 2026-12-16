/**
 * @file dimmer_runtime.c
 * @brief FreeRTOS control task: single owner of the dimmer state machine.
 *
 * Every DIMMER_CONTROL_TICK_MS the control task
 * - takes over faults reported by other tasks (dimmer_runtime_trip()),
 * - executes queued commands of each client (CAN, BLE, debug) and answers them in
 *   the reply queue of that client,
 * - retries the start restore every 100 ms,
 * - evaluates the buttons (PA4..PA7, active low),
 * - submits a settings snapshot when a save is due (with backoff on errors),
 * - stores the output configuration (key 3) OUTPUT_SAVE_DELAY_MS after its last change,
 * - factory reset button: BTN1 held from power-on for 10 s (ERR LED blinks after 2 s)
 *   resets name, NMEA 2000 and BLE settings (level B, factory_reset.h); BTN1 is hidden
 *   from the dimmer until it is released,
 * - drives the ERR LED (PB10) and the heartbeat LED (PB15, pattern by CAN state),
 * - publishes a copy of the channel state for other tasks.
 *
 * Output stage: output_stage.c switches the outputs (dimmer_apply callback), measures
 * the load current and trips a channel above its trip current. Builds with the
 * bring-up guard (DIMMER_BRINGUP_LOCK) apply ON only to released channels (debug
 * console "unlock", BLE UNLOCK); OFF is always real.
 */
#include "dimmer_runtime.h"
#include "can_runtime.h"
#include "ble_runtime.h"
#include "output_stage.h"
#include "dimmer_storage.h"
#include "storage_service.h"
#include "factory_reset.h"
#include "status_led.h"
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
/* Static RTOS objects (no heap): control task and one command/reply queue pair per client. */
static StaticTask_t control_tcb;
static StackType_t control_stack[1024];
/** @brief Queue depth and commands executed per control cycle of each client (CAN, BLE, debug). */
static const unsigned client_depth[DIMMER_CLIENTS]={16u,8u,4u}, client_burst[DIMMER_CLIENTS]={8u,4u,1u};
static StaticQueue_t command_tcb[DIMMER_CLIENTS], reply_tcb[DIMMER_CLIENTS];
typedef struct { dimmer_command command; uint32_t epoch; } queued_command;
static uint8_t can_commands[16*sizeof(queued_command)], can_replies[16*sizeof(dimmer_reply)];
static uint8_t ble_commands[8*sizeof(queued_command)], ble_replies[8*sizeof(dimmer_reply)];
static uint8_t debug_commands[4*sizeof(queued_command)], debug_replies[4*sizeof(dimmer_reply)];
static uint8_t *const command_memory[DIMMER_CLIENTS]={can_commands,ble_commands,debug_commands};
static uint8_t *const reply_memory[DIMMER_CLIENTS]={can_replies,ble_replies,debug_replies};
static QueueHandle_t commands[DIMMER_CLIENTS], replies[DIMMER_CLIENTS];
/** @brief Number of control task cycles; read with the debugger to check the task runs. */
volatile uint32_t dimmer_control_cycles;
/** @brief Last result of the settings store (boot load or last save); drives the ERR LED. */
volatile store_result dimmer_storage_status=STORE_NOT_READY;
/** @brief Number of completed dimmer save operations (any result), for the debug console. */
volatile uint32_t dimmer_storage_saves;
/** @brief Delay between the last change of the output configuration and its save, ms. */
#define OUTPUT_SAVE_DELAY_MS 2000u
/** @brief Output configuration as stored; written by the control task, copied under a critical section. */
static output_config output_cfg;
/** @brief Change counter of output_cfg, saved revision and time of the last change. */
static uint32_t output_revision, output_saved, output_changed_at;
/** @brief Last result of the output configuration store (boot load or last save). */
volatile store_result dimmer_output_storage_status=STORE_NOT_READY;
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
/** @brief Hands the output configuration to the output stage. */
static void output_apply(const output_config *c) {
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) (void)output_stage_set_trip(i,c->trip_ma[i]);
    output_stage_set_enabled(c->enabled);
    output_stage_set_linear(c->linear);
    (void)output_stage_set_pwm_hz(c->pwm_hz);
    output_stage_set_hw_trip(output_config_hw_trip(c));
}
/**
 * @brief DIMMER_CMD_OUTPUT: enables/disables a channel, sets its trip current and dimming curve.
 *
 * A channel that gets disabled is switched off first (LAST stays), so a disabled
 * channel is never left on. Changes are stored after OUTPUT_SAVE_DELAY_MS.
 */
static dimmer_result output_command(const dimmer_command *c, uint32_t now) {
    if(c->channel>=DIMMER_CHANNELS || !output_config_trip_valid(c->trip_ma)) return DIMMER_INVALID;
    uint8_t bit=(uint8_t)(1u<<c->channel);
    uint8_t enabled=c->on ? (uint8_t)(output_cfg.enabled|bit) : (uint8_t)(output_cfg.enabled&~bit);
    uint8_t lin=c->linear ? (uint8_t)(output_cfg.linear|bit) : (uint8_t)(output_cfg.linear&~bit);
    uint8_t onoff=c->on_off ? (uint8_t)(output_cfg.on_off|bit) : (uint8_t)(output_cfg.on_off&~bit);
    if(!c->on) {
        dimmer_result r=dimmer_set(&controller,c->channel,false,0,now);
        if(r!=DIMMER_OK) return r;
    }
    dimmer_result r=dimmer_set_on_off(&controller,c->channel,c->on_off,now);
    if(r!=DIMMER_OK) return r;
    if(enabled==output_cfg.enabled && lin==output_cfg.linear && onoff==output_cfg.on_off && c->trip_ma==output_cfg.trip_ma[c->channel]) {
        output_apply(&output_cfg); /* also undoes a temporary debug trip current */
        return DIMMER_OK;
    }
    taskENTER_CRITICAL(); output_cfg.enabled=enabled; output_cfg.linear=lin; output_cfg.on_off=onoff; output_cfg.trip_ma[c->channel]=c->trip_ma; taskEXIT_CRITICAL();
    output_apply(&output_cfg);
    output_revision++; output_changed_at=now;
    return DIMMER_OK;
}
/** @brief DIMMER_CMD_PWM: PWM frequency of all channels (not stored: 1 kHz after every start). */
static dimmer_result pwm_command(const dimmer_command *c) {
    if(!pwm_hz_valid(c->pwm_hz)) return DIMMER_INVALID;
    if(c->pwm_hz==output_cfg.pwm_hz) return DIMMER_OK;
    taskENTER_CRITICAL(); output_cfg.pwm_hz=c->pwm_hz; taskEXIT_CRITICAL();
    output_apply(&output_cfg);
    return DIMMER_OK;
}
/** @brief DIMMER_CMD_START: start option of all channels (applies at the next start). */
static dimmer_result start_command(const dimmer_command *c, uint32_t now) {
    if(c->start_off==output_cfg.start_off) return DIMMER_OK;
    taskENTER_CRITICAL(); output_cfg.start_off=c->start_off; taskEXIT_CRITICAL();
    output_revision++; output_changed_at=now;
    return DIMMER_OK;
}
/** @brief DIMMER_CMD_NAME: name of one channel (0..OUTPUT_NAME_MAX bytes). */
static dimmer_result name_command(const dimmer_command *c, uint32_t now) {
    if(c->channel>=DIMMER_CHANNELS || c->name_length>OUTPUT_NAME_MAX || !output_config_name_valid(c->name,c->name_length)) return DIMMER_INVALID;
    char name[OUTPUT_NAME_MAX+1u]; memcpy(name,c->name,c->name_length); name[c->name_length]=0;
    if(!strcmp(name,output_cfg.names[c->channel])) return DIMMER_OK;
    taskENTER_CRITICAL(); memcpy(output_cfg.names[c->channel],name,sizeof name); taskEXIT_CRITICAL();
    output_revision++; output_changed_at=now;
    return DIMMER_OK;
}
/** @brief Executes one queued command on the dimmer. */
static dimmer_result execute(const dimmer_command *c, uint32_t now) {
    if(c->kind==DIMMER_CMD_OUTPUT) return output_command(c,now);
    if(c->kind==DIMMER_CMD_PWM) return pwm_command(c);
    if(c->kind==DIMMER_CMD_START) return start_command(c,now);
    if(c->kind==DIMMER_CMD_NAME) return name_command(c,now);
    return c->kind==DIMMER_CMD_SET ? dimmer_set(&controller,c->channel,c->on,c->brightness,now)
        : c->kind==DIMMER_CMD_RESET_FAULT ? dimmer_reset_fault(&controller,c->channel)
        : c->kind==DIMMER_CMD_CONFIGURE ? dimmer_configure(&controller,c->channel,c->low_light,now) : DIMMER_INVALID;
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
    /* Output configuration first: the restore below must see the enabled mask. */
    output_config_default(&output_cfg);
    settings_value out_value; store_result out_status=storage_service_boot(SETTINGS_KEY_OUTPUT,&out_value);
    if(out_status==STORE_OK && !output_config_decode(&out_value,&output_cfg)) { output_config_default(&output_cfg); out_status=STORE_CORRUPT; }
    output_apply(&output_cfg);
    for(unsigned i=0;i<DIMMER_CHANNELS;i++) (void)dimmer_set_on_off(&controller,i,((output_cfg.on_off>>i)&1u)!=0u,0u);
    dimmer_output_storage_status=out_status;
    if(status==STORE_OK) {
        dimmer_snapshot initial;
        bool ok=dimmer_storage_decode(&boot,&initial);
        /* Start option "stay off": the ON states are not restored, LAST stays for the next switch-on. */
        if(ok && output_cfg.start_off) for(unsigned i=0;i<DIMMER_CHANNELS;i++) initial.channels[i].on=false;
        if(!ok || !dimmer_restore(&controller,&initial))status=STORE_CORRUPT;
        else {
            uint32_t now=(uint32_t)(xTaskGetTickCount()*portTICK_PERIOD_MS);
            for(unsigned i=0;i<DIMMER_CHANNELS;i++) if(!(output_cfg.enabled & (1u<<i)))
                (void)dimmer_set(&controller,i,false,0,now);
            dimmer_restore_try(&controller,now);
        }
    }
    dimmer_storage_status=status;
    uint32_t last_store_attempt=0,last_restore_try=0,store_backoff=1000u;
    uint32_t output_attempt=0,output_backoff=1000u; bool output_busy=false;
    TickType_t wake=xTaskGetTickCount();
    factory_button reset_button;
    factory_button_start(&reset_button,((~GPIOA->IDR>>4)&1u)!=0u,(uint32_t)(xTaskGetTickCount()*portTICK_PERIOD_MS));
    bool reset_queued=false;
    for(;;) {
        uint32_t now=(uint32_t)(xTaskGetTickCount()*portTICK_PERIOD_MS);
        for(unsigned i=0;i<DIMMER_CHANNELS;i++) {
            taskENTER_CRITICAL(); uint32_t f=pending_fault[i]; pending_fault[i]=0; taskEXIT_CRITICAL();
            if(f) dimmer_trip(&controller,i,f,now);
        }
        /* Bounded work per client; leave queued requests untouched if replies cannot be delivered. */
        for(unsigned k=0;k<DIMMER_CLIENTS;k++) {
            for(unsigned n=0;n<client_burst[k] && uxQueueSpacesAvailable(replies[k]);n++) {
                queued_command q; if(xQueueReceive(commands[k],&q,0)!=pdPASS) break;
                const dimmer_command c=q.command;
                dimmer_result r=dimmer_command_stale(&controller,&c,q.epoch) ? DIMMER_LOCKED : execute(&c,now);
                /* Publish first, so the reply consumer never reads state older than its result. */
                taskENTER_CRITICAL(); memcpy(published,controller.channels,sizeof published); taskEXIT_CRITICAL();
                dimmer_reply reply={c.request_id,c.channel,r};
                if(xQueueSend(replies[k],&reply,0)!=pdPASS) fatal();
            }
        }
        /* Restore retries until the output accepts it; user commands and trips cancel it. */
        if((uint32_t)(now-last_restore_try)>=100u){last_restore_try=now;dimmer_restore_try(&controller,now);}
        uint8_t mask=(uint8_t)((~GPIOA->IDR>>4)&15u);
        bool hide_btn1=false, reset_led=false;
        if(factory_button_poll(&reset_button,(mask&1u)!=0u,now,&hide_btn1,&reset_led) && !reset_queued)
            reset_queued=storage_service_factory_reset(factory_reset_keys(FACTORY_BUTTON_LEVEL)); /* restarts the MCU */
        if(hide_btn1) mask&=(uint8_t)~1u;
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
        if(storage_service_poll(SETTINGS_KEY_OUTPUT,&completion)) {
            output_busy=false; dimmer_output_storage_status=completion.result;
            if(completion.result==STORE_OK){output_saved=completion.revision;output_backoff=1000u;}
            else if(output_backoff<60000u)output_backoff*=2u;
        }
        if(output_revision!=output_saved && !output_busy && (uint32_t)(now-output_changed_at)>=OUTPUT_SAVE_DELAY_MS &&
           (uint32_t)(now-output_attempt)>=output_backoff) {
            settings_value value; output_attempt=now;
            if(output_config_encode(&output_cfg,&value)) output_busy=storage_service_submit(&value,output_revision);
        }
        bool fault=can_runtime_error() || (dimmer_storage_status!=STORE_OK && dimmer_storage_status!=STORE_EMPTY && dimmer_storage_status!=STORE_NOT_FOUND);
        for(unsigned i=0;i<DIMMER_CHANNELS;i++) fault|=controller.channels[i].faults!=0;
        if(hide_btn1) fault=reset_led || reset_queued; /* reset button: blinks 2..10 s, on once queued */
        GPIOB->BSRR=fault ? 1u<<10 : 1u<<(10+16);
        GPIOB->BSRR=status_led_heartbeat(can_runtime_connected(),now) ? 1u<<15 : 1u<<(15+16);
        taskENTER_CRITICAL(); memcpy(published,controller.channels,sizeof published); taskEXIT_CRITICAL();
        dimmer_control_cycles++;
        (void)xTaskDelayUntil(&wake,pdMS_TO_TICKS(DIMMER_CONTROL_TICK_MS));
    }
}
/* Public API: see dimmer_runtime.h. */
bool dimmer_runtime_submit_from(dimmer_client k, const dimmer_command *c) {
    if((unsigned)k>=DIMMER_CLIENTS || !c || !commands[k]) return false;
    queued_command q={*c,0};
    taskENTER_CRITICAL();
    if(c->channel<DIMMER_CHANNELS) q.epoch=controller.fault_epoch[c->channel];
    taskEXIT_CRITICAL();
    return xQueueSend(commands[k],&q,0)==pdPASS;
}
bool dimmer_runtime_reply_to(dimmer_client k, dimmer_reply *r) {
    return (unsigned)k<DIMMER_CLIENTS && r && replies[k] && xQueueReceive(replies[k],r,0)==pdPASS;
}
bool dimmer_runtime_submit(const dimmer_command *c) { return dimmer_runtime_submit_from(DIMMER_CLIENT_CAN,c); }
bool dimmer_runtime_reply(dimmer_reply *r) { return dimmer_runtime_reply_to(DIMMER_CLIENT_CAN,r); }
void dimmer_runtime_trip(unsigned channel, uint32_t faults) {
    if(channel>=DIMMER_CHANNELS) return;
    taskENTER_CRITICAL(); pending_fault[channel]|=faults; taskEXIT_CRITICAL();
}
#if defined(DIMMER_DEBUG_UART) && DIMMER_DEBUG_UART
bool dimmer_runtime_debug_submit(const dimmer_command *c) { return dimmer_runtime_submit_from(DIMMER_CLIENT_DEBUG,c); }
bool dimmer_runtime_debug_reply(dimmer_reply *r) { return dimmer_runtime_reply_to(DIMMER_CLIENT_DEBUG,r); }
#endif
uint32_t dimmer_runtime_released(void) { return output_stage_released(); }
void dimmer_runtime_output_config(output_config *out) {
    if(!out) return;
    taskENTER_CRITICAL(); *out=output_cfg; taskEXIT_CRITICAL();
}
void dimmer_runtime_get_state(dimmer_channel out[DIMMER_CHANNELS]) {
    if(!out) return;
    taskENTER_CRITICAL(); memcpy(out,published,sizeof published); taskEXIT_CRITICAL();
}
/* Order matters: outputs off first, then storage, queues, control task, CAN and BLE task, scheduler. */
void dimmer_runtime_start(void) {
    all_off(); dimmer_init(&controller,output_stage_apply,0);
    if(!storage_service_start())fatal();
    memcpy(published,controller.channels,sizeof published);
    for(unsigned k=0;k<DIMMER_CLIENTS;k++) {
        commands[k]=xQueueCreateStatic(client_depth[k],sizeof(queued_command),command_memory[k],&command_tcb[k]);
        replies[k]=xQueueCreateStatic(client_depth[k],sizeof(dimmer_reply),reply_memory[k],&reply_tcb[k]);
        if(!commands[k] || !replies[k]) fatal();
    }
    if(!xTaskCreateStatic(control_task,"DimmerControl",1024,0,4,control_stack,&control_tcb)) fatal();
    if(!output_stage_start())fatal();
    if(!can_runtime_start())fatal();
    if(!ble_runtime_start())fatal();
#if defined(DIMMER_DEBUG_UART) && DIMMER_DEBUG_UART
    (void)debug_console_start(); /* bring-up aid only: the device runs without it */
#endif
    vTaskStartScheduler(); fatal();
}
/** @brief FreeRTOS stack overflow hook: treated as fatal error. */
void vApplicationStackOverflowHook(TaskHandle_t task, char *name) { (void)task; (void)name; fatal(); }
