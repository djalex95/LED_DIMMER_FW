/**
 * @file storage_service.c
 * @brief Storage task: the only user of the M24C04 EEPROM (I2C1).
 *
 * At start the task opens the settings store and caches the stored values of
 * all clients (dimmer, NMEA 2000, output configuration, BLE security). Afterwards it executes write requests from
 * a queue, one inflight request per client, and reports the result in a
 * per-client completion queue. The EEPROM write protect (PC8) is released only
 * while a write runs. A factory reset removes records and restarts the MCU from this task,
 * so no other client can write after the removal.
 */
#include "storage_service.h"
#include "dimmer_storage.h"
#include "output_config.h"
#include "ble_security.h"
#include "n2k_m24c04.h"
#include "mx_i2c1.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include <string.h>
/** @brief Queued request: write value, or factory reset (value.key 0, revision = key mask). */
typedef struct { settings_value value; uint32_t revision; } request;
/* Store state; written by the worker task only (boot values under critical section). */
#define CLIENTS 4u /**< dimmer, N2K, output configuration, BLE security */
static settings_store store;
static settings_value boot_values[CLIENTS];
static store_result boot_status=STORE_NOT_READY;
static bool busy[CLIENTS], initialized;
static volatile bool factory_pending;      /* reset queued: no more writes */
static volatile store_result factory_result=STORE_OK; /* result of a failed reset (success restarts) */
static StaticTask_t task_control;
static StackType_t task_stack[2048];
static QueueHandle_t requests, completions[CLIENTS];
static StaticQueue_t request_control,completion_control[CLIENTS];
static uint8_t request_memory[4*sizeof(request)],completion_memory[CLIENTS][sizeof(storage_completion)];
/** @brief Maps a settings key to the client index (0 dimmer, 1 N2K, 2 output configuration, 3 BLE security, -1 unknown). */
static int client(uint8_t key){return key==SETTINGS_KEY_DIMMER ? 0 : key==SETTINGS_KEY_N2K ? 1 : key==SETTINGS_KEY_OUTPUT ? 2 : key==SETTINGS_KEY_BLE ? 3 : -1;}
/* EEPROM adapter for n2k_m24c04 on top of the HAL2 I2C master API. The HAL2 timeout covers the whole
   transfer: a 256-byte read takes ~23 ms at 100 kHz, so reads get 100 ms; 16-byte page writes keep 20 ms. */
static bool read_page(void *ctx,uint8_t dev,uint8_t addr,uint8_t *out,size_t len){
    return HAL_I2C_MASTER_MemRead(ctx,(uint32_t)dev<<1,addr,HAL_I2C_MEM_ADDR_8BIT,out,(uint32_t)len,100)==HAL_OK;
}
static bool write_page(void *ctx,uint8_t dev,uint8_t addr,const uint8_t *in,size_t len){
    return HAL_I2C_MASTER_MemWrite(ctx,(uint32_t)dev<<1,addr,HAL_I2C_MEM_ADDR_8BIT,in,(uint32_t)len,20)==HAL_OK;
}
/* HAL2 PollForSlaveReady makes a single attempt and fails on the first NACK. The M24C04 NACKs its
   address during the internal write cycle (tW max 5 ms), so poll every millisecond for up to 20 ms. */
static bool ready(void *ctx,uint8_t dev){
    TickType_t start=xTaskGetTickCount();
    for(;;){
        if(HAL_I2C_MASTER_PollForSlaveReady(ctx,(uint32_t)dev<<1,5)==HAL_OK)return true;
        if(xTaskGetTickCount()-start>=pdMS_TO_TICKS(20))return false;
        vTaskDelay(1);
    }
}
static n2k_m24c04 eeprom;
/* settings_io adapter; write_bytes() releases write protect around each write. */
static bool read_bytes(void *ctx,uint16_t off,uint8_t *out,size_t n){return n2k_m24c04_read(ctx,off,out,n);}
static bool write_bytes(void *ctx,uint16_t off,const uint8_t *in,size_t n){
    GPIOC->BSRR=1u<<(8+16); /* WP low only for the complete page-write/ACK sequence. */
    bool ok=n2k_m24c04_write(ctx,off,in,n);
    GPIOC->BSRR=1u<<8;return ok;
}
/** @brief Checks that the stored records of all clients decode; makes the store read-only otherwise. */
static store_result validate_loaded(void){
    settings_value v;dimmer_snapshot d;n2k_settings n;output_config o;ble_security b;
    if(settings_get(&store,SETTINGS_KEY_BLE,&v)==STORE_OK){
        if(v.schema!=1 && v.schema!=BLE_SECURITY_SCHEMA)return STORE_UNSUPPORTED;
        if(!ble_security_decode(&v,&b))return STORE_CORRUPT;
    }
    if(settings_get(&store,SETTINGS_KEY_OUTPUT,&v)==STORE_OK){
        if(v.schema<1u || v.schema>OUTPUT_CONFIG_SCHEMA)return STORE_UNSUPPORTED; /* schemas 1..3 are migrated on load */
        if(!output_config_decode(&v,&o))return STORE_CORRUPT;
    }
    if(settings_get(&store,SETTINGS_KEY_DIMMER,&v)==STORE_OK){
        if(v.schema<1u || v.schema>DIMMER_STORAGE_SCHEMA)return STORE_UNSUPPORTED; /* schema 1 is migrated on load */
        if(!dimmer_storage_decode(&v,&d))return STORE_CORRUPT;
    }
    if(settings_get(&store,SETTINGS_KEY_N2K,&v)==STORE_OK){
        if(v.schema!=N2K_SETTINGS_SCHEMA)return STORE_UNSUPPORTED;
        if(!n2k_settings_decode(&n,v.schema,v.data,v.length))return STORE_CORRUPT;
    }
    return STORE_OK;
}
/** @brief Opens the store and validates its content. */
static store_result open_store(settings_io io){
    store_result r=settings_open(&store,io);
    if(r==STORE_OK){store_result v=validate_loaded();if(v!=STORE_OK){store.writable=false;r=v;}}
    /* Migrate before exposing records to any application task. The next
       startup also repairs an interrupted second-slot rewrite. */
    settings_value value;
    if(r==STORE_OK && ble_security_keyed() && settings_get(&store,SETTINGS_KEY_BLE,&value)==STORE_OK) {
        if(value.schema==1) {
            ble_security old;
            if(!ble_security_decode(&value,&old) || !ble_security_encode(&old,&value)) return STORE_CORRUPT;
            r=settings_put(&store,&value);
            if(r!=STORE_OK) return r;
            store.refresh_backup=true;
        }
        if(store.refresh_backup) r=settings_refresh(&store);
    }
    return r;
}
/**
 * @brief Storage task (priority 1). Opens the store (with 5 retries on I2C errors) and serves requests.
 * @param arg Unused.
 */
static void worker(void *arg){
    (void)arg;
    eeprom=(n2k_m24c04){0};eeprom.context=mx_i2c1_i2c_gethandle();eeprom.base_address=0x50;
    eeprom.read=read_page;eeprom.write=write_page;eeprom.ready=ready;
    settings_io io={&eeprom,read_bytes,write_bytes};
    GPIOC->BSRR=1u<<8;
    store_result r=open_store(io);
    /* A transient I2C fault at power-up must not disable storage until the next reset. */
    for(unsigned retry=0;r==STORE_IO_ERROR && retry<5u;retry++){vTaskDelay(pdMS_TO_TICKS(20));r=open_store(io);}
    taskENTER_CRITICAL();
    if(r==STORE_OK){(void)settings_get(&store,SETTINGS_KEY_DIMMER,&boot_values[0]);(void)settings_get(&store,SETTINGS_KEY_N2K,&boot_values[1]);(void)settings_get(&store,SETTINGS_KEY_OUTPUT,&boot_values[2]);(void)settings_get(&store,SETTINGS_KEY_BLE,&boot_values[3]);}
    boot_status=r;taskEXIT_CRITICAL();
    for(;;){
        request req;if(xQueueReceive(requests,&req,portMAX_DELAY)!=pdPASS)continue;
        store_result result=STORE_NOT_READY;
        if(!req.value.key){ /* factory reset */
            if(boot_status==STORE_OK || boot_status==STORE_EMPTY){
                result=store.writable ? STORE_OK : open_store(io);
                if(result==STORE_OK || result==STORE_EMPTY)result=settings_remove(&store,req.revision);
                /* The channel names belong to the names (key 2) but live in the output record:
                   clear them there, the rest of the output configuration stays. */
                settings_value v;output_config o;
                if(result==STORE_OK && (req.revision&(1u<<SETTINGS_KEY_N2K)) && settings_get(&store,SETTINGS_KEY_OUTPUT,&v)==STORE_OK &&
                   output_config_decode(&v,&o)){memset(o.names,0,sizeof o.names);if(output_config_encode(&o,&v))result=settings_put(&store,&v);}
            }
            if(result==STORE_OK){vTaskDelay(pdMS_TO_TICKS(20));NVIC_SystemReset();}
            factory_result=result;factory_pending=false;
            continue;
        }
        if(boot_status==STORE_OK || boot_status==STORE_EMPTY){
            if(!store.writable) { result=open_store(io); }
            else result=STORE_OK;
            if(result==STORE_OK || result==STORE_EMPTY)result=settings_put(&store,&req.value);
        }
        storage_completion done={req.revision,result};
        int index=client(req.value.key);
        if(index>=0)(void)xQueueOverwrite(completions[index],&done);
    }
}
/* Public API: see storage_service.h. */
bool storage_service_start(void){
    if(initialized)return false;
    requests=xQueueCreateStatic(4,sizeof(request),request_memory,&request_control);
    for(unsigned i=0;i<CLIENTS;i++)completions[i]=xQueueCreateStatic(1,sizeof(storage_completion),completion_memory[i],&completion_control[i]);
    for(unsigned i=0;i<CLIENTS;i++)if(!completions[i])return false;
    if(!requests)return false;
    initialized=true;
    return xTaskCreateStatic(worker,"Storage",2048,0,1,task_stack,&task_control)!=NULL;
}
store_result storage_service_boot(uint8_t key,settings_value *out){
    int i=client(key);if(i<0 || !out)return STORE_INVALID;
    taskENTER_CRITICAL();store_result r=boot_status;
    if(r==STORE_OK){if(boot_values[i].key)*out=boot_values[i];else r=STORE_NOT_FOUND;}
    taskEXIT_CRITICAL();return r;
}
bool storage_service_submit(const settings_value *v,uint32_t revision){
    if(!v)return false;
    int i=client(v->key);if(i<0)return false;
    dimmer_snapshot d;n2k_settings n;output_config o;ble_security b;
    if(factory_pending)return false;
    if(i==3 && !ble_security_decode(v,&b))return false;
    if(i==0 && !dimmer_storage_decode(v,&d))return false;
    if(i==2 && !output_config_decode(v,&o))return false;
    if(i==1 && !n2k_settings_decode(&n,v->schema,v->data,v->length))return false;
    taskENTER_CRITICAL();bool allowed=initialized && !busy[i] && (boot_status==STORE_OK || boot_status==STORE_EMPTY);
    if(allowed) { busy[i]=true; }
    taskEXIT_CRITICAL();
    if(!allowed)return false;
    request req={*v,revision};
    if(xQueueSend(requests,&req,0)==pdPASS)return true;
    taskENTER_CRITICAL();busy[i]=false;taskEXIT_CRITICAL();return false;
}
bool storage_service_poll(uint8_t key,storage_completion *out){
    int i=client(key);if(i<0 || !out || !initialized || xQueueReceive(completions[i],out,0)!=pdPASS)return false;
    taskENTER_CRITICAL();busy[i]=false;taskEXIT_CRITICAL();return true;
}
bool storage_service_factory_reset(uint32_t key_mask){
    if(!key_mask)return false;
    taskENTER_CRITICAL();bool allowed=initialized && !factory_pending && (boot_status==STORE_OK || boot_status==STORE_EMPTY);
    if(allowed)factory_pending=true;
    taskEXIT_CRITICAL();
    if(!allowed)return false;
    request req={{0},key_mask};
    /* Wait for queue space: a reset must not get lost behind ordinary saves. */
    if(xQueueSend(requests,&req,pdMS_TO_TICKS(500))==pdPASS)return true;
    factory_pending=false;return false;
}
store_result storage_service_factory_result(void){return factory_result;}
bool storage_service_writable(void){
    taskENTER_CRITICAL();bool ok=initialized && !factory_pending && (boot_status==STORE_OK || boot_status==STORE_EMPTY);
    taskEXIT_CRITICAL();return ok;
}
store_result storage_n2k_load(n2k_settings *out){
    if(!out)return STORE_INVALID;
    settings_value v;store_result r=storage_service_boot(SETTINGS_KEY_N2K,&v);
    if(r!=STORE_OK)return r;
    return n2k_settings_decode(out,v.schema,v.data,v.length) ? STORE_OK : STORE_CORRUPT;
}
bool storage_n2k_submit(const n2k_node *node){
    settings_value v={0};uint32_t revision;
    v.key=SETTINGS_KEY_N2K;v.schema=N2K_SETTINGS_SCHEMA;v.length=N2K_SETTINGS_ENCODED_SIZE;
    return n2k_persist_snapshot(node,v.data,sizeof v.data,&revision) && storage_service_submit(&v,revision);
}
bool storage_n2k_poll(n2k_node *node,store_result *result){
    if(!node || !result)return false;
    storage_completion c;if(!storage_service_poll(SETTINGS_KEY_N2K,&c))return false;
    *result=c.result;if(c.result==STORE_OK)n2k_settings_saved(node,c.revision);return true;
}
