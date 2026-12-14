/**
 * @file can_runtime.c
 * @brief CAN task: FDCAN1 (250 kbit/s), NMEA 2000 node and CAN bridge.
 *
 * - The FDCAN RX FIFO 0 interrupt copies frames into a queue (DIMMER_CAN_RX_DEPTH).
 * - The task (priority 3, 1 ms loop) feeds the frames into the N2K node, polls
 *   the node (address claim, heartbeat, status reports) and the bridge.
 * - NMEA 2000 settings (address, instances, texts) are stored 10 s after a change.
 * - Bus-off: CAN standby, peripheral re-initialised, new claim after 1 s.
 * - Update request (ENTER): the reply is sent, then the MCU resets into the bootloader.
 * - Configuration requests of the BLE task (name, address, instances) are applied with
 *   n2k_configure() in the task loop; node information is published every loop.
 * - PGN 65280: measured mean current per channel and its supply voltage, each channel once
 *   per DIMMER_CAN_MEASURE_MS (can_bridge_measure()); invalid readings are sent as unavailable.
 * - can_runtime_error() drives the ERR LED (claim failed, storage error, frame loss in the last 10 s).
 */
#include "can_runtime.h"
#include "can_config.h"
#include "can_bridge.h"
#include "storage_service.h"
#include "n2k_stm32_hal2.h"
#include "mx_fdcan1.h"
#include "boot_shared.h"
#include "dimmer_version.h"
#include "device_id.h"
#include "output_stage.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include <string.h>
#include <stdio.h>
/* Node, bridge and static RTOS objects of the CAN task. */
static n2k_node node;
static can_bridge bridge;
static hal_fdcan_handle_t *can;
static StaticTask_t tcb;
static StackType_t stack[2048];
static StaticQueue_t rx_tcb;
static uint8_t rx_memory[DIMMER_CAN_RX_DEPTH*sizeof(n2k_frame)];
static QueueHandle_t rx;
/* Status for the LEDs, written by the CAN task (and send path), read by the control task. */
static volatile bool failed=true;
static volatile uint32_t last_activity;
static volatile bool activity_seen;
/* Published for the BLE task: claimed address (254 = none) and the device name. */
static volatile uint8_t published_address=N2K_NULL;
static char published_name[DEVICE_NAME_MAX+1u];
static volatile bool name_ready;
/** @brief Publishes the first DEVICE_NAME_MAX characters of @p description as device name. */
static void publish_name(const char *description) {
    size_t n=0;while(n<DEVICE_NAME_MAX && description[n])n++;
    taskENTER_CRITICAL();memcpy(published_name,description,n);published_name[n]=0;name_ready=true;taskEXIT_CRITICAL();
}
/* Published node information (BLE GET_N2K). */
static can_n2k_info published_info;
static volatile bool info_ready;
/** @brief Configuration request slot: idle -> pending (caller) -> done (CAN task) -> idle (caller). */
enum { REQ_IDLE, REQ_PENDING, REQ_DONE };
enum { REQ_NAME, REQ_N2K };
static struct {
    volatile uint8_t state;
    uint8_t kind, address, device_instance, system_instance;
    char name[DEVICE_NAME_MAX+1u];
    can_config_result result;
} config_request;
/** @brief Applies a pending configuration request to the node (CAN task). */
static void serve_config(void) {
    if(config_request.state!=REQ_PENDING) return;
    n2k_settings s=node.settings;
    if(config_request.kind==REQ_NAME) { memset(s.description1,0,sizeof s.description1); strcpy(s.description1,config_request.name); }
    else { s.address=config_request.address; s.device_instance=config_request.device_instance; s.system_instance=config_request.system_instance; }
    can_config_result r=CAN_CONFIG_INVALID;
    if(n2k_settings_valid(&s) && n2k_configure(&node,&s)) { r=CAN_CONFIG_OK; publish_name(node.settings.description1); }
    config_request.result=r;
    taskENTER_CRITICAL(); config_request.state=REQ_DONE; taskEXIT_CRITICAL();
}
/** @brief Publishes the node information for other tasks (CAN task). */
static void publish_info(void) {
    can_n2k_info i={node.state==N2K_READY ? node.address : N2K_NULL,node.settings.address,node.settings.device_instance,
        node.settings.system_instance,(uint8_t)node.state,node.name,node.identity.manufacturer,node.identity.unique_number};
    taskENTER_CRITICAL(); published_info=i; info_ready=true; taskEXIT_CRITICAL();
}
/** @brief Hands a filled request to the CAN task and waits up to 100 ms for the result (caller task). */
static can_config_result submit_config(void) {
    taskENTER_CRITICAL(); config_request.state=REQ_PENDING; taskEXIT_CRITICAL();
    for(unsigned t=0;t<100u;t++) {
        if(config_request.state==REQ_DONE) {
            can_config_result r=config_request.result;
            taskENTER_CRITICAL(); config_request.state=REQ_IDLE; taskEXIT_CRITICAL();
            return r;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    return CAN_CONFIG_NOT_READY; /* the CAN task may still apply it; the next request picks up the slot */
}
/** @brief Takes the request slot if it is free (a late result of a timed-out request frees it). */
static bool take_slot(void) {
    bool ok=false;
    taskENTER_CRITICAL();
    if(config_request.state==REQ_DONE) config_request.state=REQ_IDLE;
    ok=config_request.state==REQ_IDLE;
    taskEXIT_CRITICAL();
    return ok;
}
/** @brief Diagnostic counters for the debugger: queue overflows, lost FIFO frames, bus-off events, foreign replies. */
volatile uint32_t dimmer_can_rx_dropped, dimmer_can_hw_lost, dimmer_can_bus_offs, dimmer_can_reply_mismatch;
/** @brief Request id of the last command submitted by the CAN task. */
static uint32_t request_id;
/* Identity of bootloader and running image for INFO (schema 2). Only an image linked
   for the boot slot and started by a bootloader with info block can enter update mode. */
can_boot_info can_runtime_boot_info(void) {
    can_boot_info b={0};
    const volatile uint32_t *info=(const volatile uint32_t *)BOOT_INFO_ADDR;
    b.boot_present=SCB->VTOR==0x08012000u && info[0]==BOOT_INFO_MAGIC && info[2]==~info[1];
    if(b.boot_present) {
        b.boot_version=info[1];
        const volatile uint8_t *h=(const volatile uint8_t *)0x08010000u; /* manifest header, boot_image.h */
        if(h[0]=='L' && h[1]=='D' && h[2]=='I' && h[3]=='M') {
            b.app_version=*(const volatile uint32_t *)(h+16);b.app_length=*(const volatile uint32_t *)(h+24);
        }
    }
    return b;
}
/* Hand over to the bootloader through TAMP backup registers and reset. Outputs follow
   the reset state; the bootloader drives all gates LOW first. EEPROM records are
   written alternately with CRC, so an interrupted save cannot corrupt the valid one. */
__attribute__((noreturn)) void can_runtime_enter_bootloader(void) {
    taskDISABLE_INTERRUPTS();GPIOB->BSRR=1u<<14; /* CAN standby */
    RCC->APB3ENR|=RCC_APB3ENR_RTCAPBEN;(void)RCC->APB3ENR;PWR->RTCCR|=PWR_RTCCR_DRTCP;
    TAMP->BKP0R=BOOT_REQUEST_UPDATE;TAMP->BKP1R=~BOOT_REQUEST_UPDATE;__DSB();
    NVIC_SystemReset();
}
/** @brief Current time in ms from the RTOS tick. */
static uint32_t now_ms(void) { return (uint32_t)(xTaskGetTickCount()*portTICK_PERIOD_MS); }
/* n2k_callbacks: send/cancel frames through the HAL2 port, read state, execute commands. */
/** @brief can_bridge::output_config: current output configuration of the control task. */
static void output_config_read(void *ctx,output_config *out){(void)ctx;dimmer_runtime_output_config(out);}
static bool send_frame(void *ctx,const n2k_frame *f) {
    (void)ctx;bool ok=n2k_hal2_send(can,f);
    if(ok){last_activity=now_ms();activity_seen=true;}return ok;
}
static bool cancel(void *ctx) { (void)ctx;return n2k_hal2_cancel(can); }
static void state(void *ctx,dimmer_channel out[DIMMER_CHANNELS]) { (void)ctx;dimmer_runtime_get_state(out); }
/** @brief PGN 65280 reading: mean current (invalid -> 0xFFFF) and supply of the channel in 10 mV. */
static void measure(void *ctx,unsigned ch,uint16_t *ma,uint16_t *cv) {
    (void)ctx;output_current c;output_stage_current(ch,&c);
    *ma=c.valid ? (c.mean_ma<0xFFFFu ? c.mean_ma : 0xFFFEu) : 0xFFFFu;
    uint16_t v1=OUTPUT_UNKNOWN,v2=OUTPUT_UNKNOWN;output_stage_supply(&v1,&v2);
    uint16_t mv=((ch<2u)==(DIMMER_CAN_VIN_CH12==2u)) ? v2 : v1;
    *cv=mv==OUTPUT_UNKNOWN ? 0xFFFFu : (uint16_t)((mv+5u)/10u);
}
/**
 * @brief Submits a command to the control task and waits for its reply.
 * @param ctx     Unused.
 * @param command Command (request_id is assigned here).
 * @return Result of the execution, or DIMMER_NOT_READY if the queue was full.
 */
static dimmer_result execute(void *ctx,const dimmer_command *command) {
    (void)ctx;dimmer_command c=*command;c.request_id=++request_id;
    if(!dimmer_runtime_submit(&c))return DIMMER_NOT_READY;
    /* CAN is currently the sole reply consumer. Do not time out an accepted
       request: otherwise it could execute later after a negative CAN ACK. */
    for(;;) {
        dimmer_reply r;
        if(dimmer_runtime_reply(&r)) {
            if(r.request_id==c.request_id)return r.result;
            dimmer_can_reply_mismatch++; /* Ownership violation: latched below, never cleared. */
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}
/** @brief FDCAN1 interrupt line 0 (RX FIFO 0). */
void FDCAN1_IT0_IRQHandler(void) { HAL_FDCAN_Line0_IRQHandler(can); }
/** @brief HAL callback: moves up to 32 received frames into the RX queue, counts losses. */
void HAL_FDCAN_RxFifo0Callback(hal_fdcan_handle_t *h,uint32_t flags) {
    if(h!=can || !rx)return;
    if(flags&HAL_FDCAN_IT_RX_FIFO_0_MSG_LOST)dimmer_can_hw_lost++;
    BaseType_t wake=pdFALSE;n2k_frame f;
    for(unsigned i=0;i<32 && n2k_hal2_receive(h,&f);i++)
        if(xQueueSendFromISR(rx,&f,&wake)!=pdPASS)dimmer_can_rx_dropped++;
    portYIELD_FROM_ISR(wake);
}
/** @brief Enables the RX interrupt, starts FDCAN1 and takes the transceiver out of standby. */
static bool enable_can(void) {
    if(HAL_FDCAN_SetInterruptGroupsToLine(can,HAL_FDCAN_IT_GROUP_RX_FIFO_0,HAL_FDCAN_IT_LINE_0)!=HAL_OK ||
       HAL_FDCAN_EnableInterrupts(can,HAL_FDCAN_IT_RX_FIFO_0_NEW_MSG|HAL_FDCAN_IT_RX_FIFO_0_MSG_LOST)!=HAL_OK ||
       HAL_FDCAN_EnableInterruptLines(can,HAL_FDCAN_IT_LINE_0)!=HAL_OK ||
       HAL_FDCAN_Start(can)!=HAL_OK)return false;
    NVIC_SetPriority(FDCAN1_IT0_IRQn,configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY);
    NVIC_ClearPendingIRQ(FDCAN1_IT0_IRQn);NVIC_EnableIRQ(FDCAN1_IT0_IRQn);
    GPIOB->BSRR=1u<<(14+16); /* CAN_STBY low: normal operation. */
    return true;
}
/**
 * @brief CAN task body.
 *
 * Loads the stored N2K settings (suspends itself if the store is unusable), builds the
 * identity (NAME unique number from the serial number if DIMMER_CAN_UNIQUE_NUMBER is 0,
 * model serial code = serial number, device_id.h), starts the node and runs the loop
 * described in the file header.
 * @param arg Unused.
 */
static void run(void *arg) {
    (void)arg;
    uint32_t uid[3]={*(volatile uint32_t *)(UID_BASE),*(volatile uint32_t *)(UID_BASE+4u),*(volatile uint32_t *)(UID_BASE+8u)};
    uint32_t serial=device_serial(uid);
    char default_name[DEVICE_NAME_MAX+1u];device_default_name(serial,default_name);
    n2k_settings settings={0};settings.address=DIMMER_CAN_PREFERRED_ADDRESS;
    strcpy(settings.description1,default_name);strcpy(settings.description2,"4 channels");
    store_result loaded;
    do {loaded=storage_n2k_load(&settings);if(loaded==STORE_NOT_READY)vTaskDelay(pdMS_TO_TICKS(5));}
    while(loaded==STORE_NOT_READY);
    /* Empty or old factory description (firmware <= 0.2.0): the device name is the factory name. */
    if(!settings.description1[0] || !strcmp(settings.description1,DEVICE_NAME_LEGACY))strcpy(settings.description1,default_name);
    publish_name(settings.description1);
    if(loaded!=STORE_OK && loaded!=STORE_EMPTY && loaded!=STORE_NOT_FOUND)vTaskSuspend(NULL);
    n2k_identity identity={0};identity.manufacturer=DIMMER_CAN_MANUFACTURER;
    identity.unique_number=DIMMER_CAN_UNIQUE_NUMBER;
    /* Not guaranteed unique (21 of 32 bits); the address claim still detects a duplicate NAME. */
    if(identity.unique_number==0)identity.unique_number=device_n2k_unique(serial);
    device_serial_text(serial,identity.serial);
    identity.product_code=1;identity.load_equivalency=DIMMER_N2K_LEN;
    identity.device_class=30;identity.device_function=140;identity.industry=4;
    identity.channels=DIMMER_CHANNELS;identity.dimmable_mask=15;
    identity.heartbeat_ms=60000;identity.report_ms=1000;
    strcpy(identity.model,"CAN LED Dimmer");strcpy(identity.software,DIMMER_APP_VERSION_TEXT);
    strcpy(identity.model_version,"STM32C552RET6");
    identity.proprietary=true; /* 61184 schema 1/2 and 126720 replies */
    bridge=(can_bridge){.node=&node,.execute=execute,.state=state,.output_config=output_config_read,.boot=can_runtime_boot_info(),
        .measure=measure,.measure_ms=DIMMER_CAN_MEASURE_MS};
    n2k_callbacks cb={&bridge,send_frame,can_bridge_output,can_bridge_message,cancel};
    if(!n2k_init(&node,&identity,&settings,&cb,now_ms()) || !enable_can())vTaskSuspend(NULL);
    uint32_t seen_revision=0,changed=now_ms(),attempt=0;
    bool recovering=false;uint32_t recovery_at=0;
    store_result persisted=STORE_OK;
    /* Frame loss is reported as ERR for 10 s after the last observed loss, not forever. */
    uint32_t seen_drops=0,last_drop=0;bool drop_seen=false;
    uint32_t enter_at=0;bool entering=false;
    for(;;) {
        uint32_t now=now_ms();hal_fdcan_protocol_status_t status;
        if(HAL_FDCAN_GetProtocolStatus(can,&status)!=HAL_OK){failed=true;vTaskDelay(pdMS_TO_TICKS(10));continue;}
        if(status.bus_off==HAL_FDCAN_BUS_OFF_FLAG_SET && !recovering) {
            dimmer_can_bus_offs++;recovering=true;recovery_at=now;
            NVIC_DisableIRQ(FDCAN1_IT0_IRQn);GPIOB->BSRR=1u<<14;
            if(HAL_FDCAN_Stop(can)!=HAL_OK){failed=true;vTaskSuspend(NULL);}
            xQueueReset(rx);
            /* Reset hardware as well: Stop alone does not discard old TX frames. */
            mx_fdcan1_deinit();can=mx_fdcan1_init();
            if(!can){failed=true;vTaskSuspend(NULL);}
            n2k_restart_claim(&node);
        }
        if(recovering) {
            failed=true;
            if((uint32_t)(now-recovery_at)>=1000u) {
                if(enable_can())recovering=false;else recovery_at=now;
            }
            vTaskDelay(pdMS_TO_TICKS(5));continue;
        }
        for(unsigned i=0;i<16;i++) {
            n2k_frame f;if(xQueueReceive(rx,&f,0)!=pdPASS)break;
            last_activity=now_ms();activity_seen=true;
            can_bridge_publish(&bridge);
            n2k_receive(&node,&f,now_ms());
            can_bridge_publish(&bridge);
        }
        serve_config();
        can_bridge_publish(&bridge);can_bridge_measure(&bridge,now_ms());n2k_poll(&node,now_ms());
        (void)storage_n2k_poll(&node,&persisted);
        if(node.revision!=seen_revision) {
            seen_revision=node.revision;changed=now;
            publish_name(node.settings.description1);
        }
        published_address=node.state==N2K_READY ? node.address : N2K_NULL;
        publish_info();
        if(node.settings_dirty && (uint32_t)(now-changed)>=10000u && (uint32_t)(now-attempt)>=1000u) {
            attempt=now;(void)storage_n2k_submit(&node);
        }
        if(bridge.enter_update) {
            /* Let the ENTER reply leave the controller (max. 200 ms), then reset. */
            /* Own flag instead of enter_at=now|1: with an even 'now', now-enter_at was -1 = 0xFFFFFFFF,
               so the 200 ms limit fired at once and the reset cut off the ENTER reply (seen 14.12.2026). */
            if(!entering){entering=true;enter_at=now;}
            uint32_t waited=now_ms()-enter_at;
            if((node.tx_count==0 && !n2k_hal2_tx_pending(can)) || waited>=200u)can_runtime_enter_bootloader();
        }
        uint32_t drops=dimmer_can_rx_dropped+dimmer_can_hw_lost;
        if(drops!=seen_drops){seen_drops=drops;last_drop=now;drop_seen=true;}
        failed=node.state==N2K_CANNOT_CLAIM || node.state==N2K_DUPLICATE_NAME || persisted!=STORE_OK ||
            dimmer_can_reply_mismatch!=0 || (drop_seen && (uint32_t)(now-last_drop)<10000u);
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}
/* Public API: see can_runtime.h. Activity = frame within the last 80 ms. */
bool can_runtime_error(void) {return failed;}
uint8_t can_runtime_bus_state(uint8_t *tec,uint8_t *rec) {
    uint32_t ecr=FDCAN1->ECR,psr=FDCAN1->PSR;
    *tec=(uint8_t)(ecr&FDCAN_ECR_TEC);
    *rec=(uint8_t)(((ecr&FDCAN_ECR_REC)>>FDCAN_ECR_REC_Pos)|((ecr&FDCAN_ECR_RP) ? 128u : 0u));
    return (psr&FDCAN_PSR_BO) ? 2u : (psr&FDCAN_PSR_EP) ? 1u : 0u;
}
bool can_runtime_activity(uint32_t now) {return activity_seen && (uint32_t)(now-last_activity)<80u;}
uint8_t can_runtime_address(void) {return published_address;}
bool can_runtime_name(char out[25]) {
    if(!out || !name_ready)return false;
    taskENTER_CRITICAL();memcpy(out,published_name,sizeof published_name);taskEXIT_CRITICAL();
    return true;
}
bool can_runtime_n2k_info(can_n2k_info *out) {
    if(!out || !info_ready) return false;
    taskENTER_CRITICAL(); *out=published_info; taskEXIT_CRITICAL();
    return true;
}
can_config_result can_runtime_set_name(const char *name, unsigned length) {
    if(!name || !length || length>DEVICE_NAME_MAX) return CAN_CONFIG_INVALID;
    if(!info_ready) return CAN_CONFIG_NOT_READY;
    if(!take_slot()) return CAN_CONFIG_BUSY;
    config_request.kind=REQ_NAME; memcpy(config_request.name,name,length); config_request.name[length]=0;
    return submit_config();
}
can_config_result can_runtime_set_n2k(uint8_t address, uint8_t device_instance, uint8_t system_instance) {
    if(!info_ready) return CAN_CONFIG_NOT_READY;
    if(!take_slot()) return CAN_CONFIG_BUSY;
    config_request.kind=REQ_N2K; config_request.address=address;
    config_request.device_instance=device_instance; config_request.system_instance=system_instance;
    return submit_config();
}
bool can_runtime_start(void) {
    can=mx_fdcan1_gethandle();GPIOB->BSRR=1u<<14;
    rx=xQueueCreateStatic(DIMMER_CAN_RX_DEPTH,sizeof(n2k_frame),rx_memory,&rx_tcb);
    return rx && xTaskCreateStatic(run,"CAN",2048,NULL,3,stack,&tcb)!=NULL;
}
