/**
 * @file ble_runtime.c
 * @brief BLE task: Proteus-IV driver on USART1 and app protocol (ble_proto.c).
 *
 * Hardware (schematic Rev 0.5): USART1 PA9 TX, PA10 RX, PA11 CTS, PA12 RTS, 115200 8N1
 * with hardware flow control (configured by the Cube code); /RESET PA15, UART_ENABLE
 * PC10 (active low), MODE_0 PC11 and MODE_1 PC12 (both low = command mode).
 *
 * - USART1 interrupt (lowest priority): received bytes go into a ring buffer and wake the
 *   task; transmit bytes come from a second ring buffer (TXFNF interrupt). RTS stops the
 *   module while the receive register is full, so no byte is lost at any priority.
 * - Task (priority 2, wakes on received bytes or every 10 ms):
 *   start: reset pulse, wait for CMD_STARTUP_IND (3 attempts, then retry every 10 s);
 *   name: CMD_GET_REQ RF_DeviceName, CMD_SET_REQ if it differs from the device name
 *   (can_runtime_name()); the module stores it in its flash and restarts. Written only
 *   on a change, so the module flash is not worn out. A changed name is applied the
 *   next time no link is open.
 *   security: PIN (RF_StaticPasskey) and RF_SecFlags from the stored record (key 4,
 *   ble_security.h; factory values PIN 123456 + static passkey without a record). Both
 *   are compared with the module after the name and written only on a difference (the
 *   module restarts after each SET). A missing record also deletes all bonds (factory
 *   state, bonds of the development phase). A new PIN (SET_PIN, "ble pin") is applied
 *   once no link is open and deletes all bonds.
 *   link: CONNECT_IND, LINKOPEN_RSP (data channel open), MAXPAYLOAD_IND, DISCONNECT_IND.
 *   data: every DATA_IND is one app message (ble_proto_handle()); the response and the
 *   events (ble_proto_poll_event()) are sent with DATA_REQ, one at a time (the next only
 *   after DATA_CNF).
 * - Dimmer commands go through the BLE client queue of the control task
 *   (DIMMER_CLIENT_BLE); the task waits up to 100 ms for the reply.
 */
#include "ble_runtime.h"
#include "ble_proto.h"
#include "adc_trace.h"

#include "proteus.h"
#include "device_id.h"
#include "dimmer_runtime.h"
#include "output_stage.h"
#include "dimmer_version.h"
#include "can_runtime.h"
#include "can_config.h"
#include "settings_store.h"
#include "boot_shared.h"
#include "ble_security.h"
#include "factory_reset.h"
#include "storage_service.h"
#include "FreeRTOS.h"
#include "task.h"
#include "stm32c5xx.h"
#include "board_otp.h"
#include <string.h>

/* Prevent preemption by the control task during one bounded packet copy.
 * Priority-zero ALERT interrupts remain enabled. */
static ble_status trace_packet(const uint8_t *a,size_t n,uint8_t *d,size_t *size)
{
    taskENTER_CRITICAL();
    ble_status st=trace_request(a,n,d,size);
    taskEXIT_CRITICAL();
    return st;
}

#define RX_SIZE 1024u /**< Receive ring size, power of two. */
#define TX_SIZE 1024u /**< Transmit ring size, power of two. */
/** @brief Time the module gets to report CMD_STARTUP_IND after the reset, ms. */
#define STARTUP_TIMEOUT_MS 1500u
/** @brief Time a confirmation (CNF) may take, ms. */
#define CNF_TIMEOUT_MS 1000u
/** @brief Retry interval after the module did not start, ms. */
#define ERROR_RETRY_MS 10000u

/* Control task (dimmer_runtime.c). */
extern volatile store_result dimmer_storage_status, dimmer_output_storage_status;

static StaticTask_t tcb;
static StackType_t stack[1024];
static TaskHandle_t task;

static uint8_t rx_buf[RX_SIZE], tx_buf[TX_SIZE];
static volatile uint32_t rx_head, rx_tail, tx_head, tx_tail;
static volatile uint32_t uart_errors;

static proteus_decoder decoder;
static ble_proto proto;
static ble_runtime_info info;          /* written by the task, copied under a critical section */
static volatile bool restart_request;
static volatile bool unbond_request;
/* Security settings (task context only, except the debug requests below). */
static ble_security security;          /* configured PIN and SecFlags */
static bool security_apply;            /* compare/write PIN and SecFlags once no link is open */
static uint32_t security_revision;
static volatile int16_t secflags_request=-1; /* debug: value to write, -1 = none */
static volatile bool pin_request;      /* debug: pin_requested is valid */
static char pin_requested[BLE_PIN_LENGTH+1u];
static uint8_t factory_request;         /* FACTORY_RESET accepted: run once the reply left */
static uint32_t factory_at;
static bool enter_pending;           /* ENTER accepted: reset into the bootloader once the reply left */
static uint32_t enter_at;
static bool tx_complete;             /* TXCOMPLETE_RSP: the last message went over the air */
static uint32_t cnf_at;               /* time of the last DATA_CNF */
static uint32_t request_id=0x42000000u; /* "B...": BLE requests */
static char applied_name[DEVICE_NAME_MAX+1u]; /* device name the module was last set to (or refused) */

/* ------------------------------------------------------------------ USART1 */

/** @brief USART1 interrupt: RX into the ring (or drop when full), TX from the ring, clear errors. */
void USART1_IRQHandler(void) {
    uint32_t isr=USART1->ISR;
    if(isr&(USART_ISR_ORE|USART_ISR_FE|USART_ISR_NE)) { USART1->ICR=USART_ICR_ORECF|USART_ICR_FECF|USART_ICR_NECF; uart_errors++; }
    BaseType_t wake=pdFALSE; bool got=false;
    while(USART1->ISR&USART_ISR_RXNE_RXFNE) {
        uint8_t b=(uint8_t)USART1->RDR;
        if(rx_head-rx_tail<RX_SIZE) { rx_buf[rx_head&(RX_SIZE-1u)]=b; rx_head++; got=true; }
        else uart_errors++;
    }
    if(USART1->CR1&USART_CR1_TXEIE_TXFNFIE) {
        while(tx_tail!=tx_head && (USART1->ISR&USART_ISR_TXE_TXFNF)) { USART1->TDR=tx_buf[tx_tail&(TX_SIZE-1u)]; tx_tail++; }
        if(tx_tail==tx_head) USART1->CR1&=~USART_CR1_TXEIE_TXFNFIE;
    }
    if(got && task) vTaskNotifyGiveFromISR(task,&wake);
    portYIELD_FROM_ISR(wake);
}
/** @brief Queues a complete frame for sending. @return false if it does not fit (nothing queued). */
static bool uart_send(const uint8_t *b, size_t n) {
    bool ok=false;
    taskENTER_CRITICAL();
    if(n<=TX_SIZE-(tx_head-tx_tail)) {
        for(size_t i=0;i<n;i++) tx_buf[(tx_head+i)&(TX_SIZE-1u)]=b[i];
        tx_head+=(uint32_t)n; ok=true;
        USART1->CR1|=USART_CR1_TXEIE_TXFNFIE;
    }
    taskEXIT_CRITICAL();
    return ok;
}
/** @brief Sends one command frame. */
static bool send_cmd(uint8_t cmd, const uint8_t *payload, uint16_t length) {
    uint8_t frame[PROTEUS_MAX_PAYLOAD+PROTEUS_OVERHEAD];
    size_t n=proteus_encode(cmd,payload,length,frame,sizeof frame);
    return n && uart_send(frame,n);
}
/** @brief Holds the module in reset (UART disabled) and empties both rings. */
static void module_off(void) {
    GPIOA->BSRR=1u<<(15+16); GPIOC->BSRR=1u<<10;
    taskENTER_CRITICAL();
    USART1->CR1&=~USART_CR1_TXEIE_TXFNFIE; tx_tail=tx_head; rx_tail=rx_head;
    taskEXIT_CRITICAL();
    proteus_decoder_reset(&decoder);
}
/** @brief Starts the module in command mode: MODE_0/1 low, UART on, 10 ms reset pulse. */
static void module_reset(void) {
    module_off();
    GPIOC->BSRR=(1u<<(11+16))|(1u<<(12+16)); /* command mode */
    GPIOC->BSRR=1u<<(10+16);                 /* UART_ENABLE low: on */
    vTaskDelay(pdMS_TO_TICKS(10));
    GPIOA->BSRR=1u<<15;                      /* release /RESET */
}

/* ------------------------------------------------------------------ protocol callbacks */

static uint32_t now_ms(void) { return (uint32_t)(xTaskGetTickCount()*portTICK_PERIOD_MS); }

/** @brief Submits a command to the control task and waits up to 100 ms for its reply. */
static dimmer_result execute(void *ctx, const dimmer_command *command, bool *busy) {
    (void)ctx;
    dimmer_command c=*command; c.request_id=++request_id;
    dimmer_reply r;
    while(dimmer_runtime_reply_to(DIMMER_CLIENT_BLE,&r)) {} /* drop late replies of timed-out requests */
    if(!dimmer_runtime_submit_from(DIMMER_CLIENT_BLE,&c)) { *busy=true; return DIMMER_NOT_READY; }
    for(unsigned t=0;t<100u;t++) {
        while(dimmer_runtime_reply_to(DIMMER_CLIENT_BLE,&r)) if(r.request_id==c.request_id) return r.result;
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    *busy=true; return DIMMER_NOT_READY;
}
static void state(void *ctx, dimmer_channel out[DIMMER_CHANNELS]) { (void)ctx; dimmer_runtime_get_state(out); }
static uint32_t released(void *ctx) { (void)ctx; return dimmer_runtime_released(); }
static bool current(void *ctx, unsigned ch, uint16_t *mean, uint16_t *peak) {
    (void)ctx;
    output_current c; output_stage_current(ch,&c);
    *mean=c.mean_ma; *peak=c.peak_ma;
    return c.valid;
}
static ble_status unlock(void *ctx, unsigned ch) { (void)ctx; return output_stage_release(ch) ? BLE_OK : BLE_INVALID; }
/** @brief Stored output configuration (control task). */
static void output_config_get(void *ctx, output_config *out) { (void)ctx; dimmer_runtime_output_config(out); }
/** @brief Maps a dimmer result (and queue-full) to the protocol status. */
static ble_status from_result(dimmer_result r, bool busy) { return busy ? BLE_BUSY : (ble_status)r; }
/**
 * @brief SET_CONFIG: output part first (disabling switches the channel off), then low-light and start option.
 *
 * Both are executed by the control task: DIMMER_CMD_OUTPUT (stored after 2 s, key 3) and
 * DIMMER_CMD_CONFIGURE (stored with the dimmer settings after 10 s).
 */
static ble_status set_config(void *ctx, unsigned ch, bool enabled, bool linear, bool on_off, uint16_t low_light, uint16_t trip_ma) {
    bool busy=false;
    dimmer_command c={0}; c.kind=DIMMER_CMD_OUTPUT; c.channel=ch; c.on=enabled; c.trip_ma=trip_ma; c.linear=linear; c.on_off=on_off;
    dimmer_result r=execute(ctx,&c,&busy);
    if(r!=DIMMER_OK || busy) return from_result(r,busy);
    dimmer_channel s[DIMMER_CHANNELS]; dimmer_runtime_get_state(s);
    if(s[ch].low_light==low_light) return BLE_OK; /* nothing to store */
    dimmer_command k={0}; k.kind=DIMMER_CMD_CONFIGURE; k.channel=ch; k.low_light=low_light;
    r=execute(ctx,&k,&busy);
    return from_result(r,busy);
}
static ble_status from_can(can_config_result r) {
    return r==CAN_CONFIG_OK ? BLE_OK : r==CAN_CONFIG_INVALID ? BLE_INVALID : r==CAN_CONFIG_BUSY ? BLE_BUSY : BLE_NOT_READY;
}
static bool get_name(void *ctx, char out[25]) { (void)ctx; return can_runtime_name(out); }
static ble_status set_name(void *ctx, const char *name, unsigned length) { (void)ctx; return from_can(can_runtime_set_name(name,length)); }
static bool get_n2k(void *ctx, ble_n2k_info *out) {
    (void)ctx; can_n2k_info i;
    if(!can_runtime_n2k_info(&i)) return false;
    out->address=i.address; out->preferred=i.preferred; out->device_instance=i.device_instance; out->system_instance=i.system_instance;
    out->state=i.state; out->name=i.name; out->manufacturer=i.manufacturer; out->unique_number=i.unique_number;
    return true;
}
static ble_status set_n2k(void *ctx, uint8_t address, uint8_t device_instance, uint8_t system_instance) {
    (void)ctx; return from_can(can_runtime_set_n2k(address,device_instance,system_instance));
}
/** @brief true for a store result that means the settings could not be loaded or saved. */
static bool store_bad(store_result s) { return s!=STORE_OK && s!=STORE_EMPTY && s!=STORE_NOT_FOUND && s!=STORE_NOT_READY; }
/**
 * @brief UPDATE (op 0x30): schema 2 INFO and ENTER, like on CAN (can_bridge_update()).
 *
 * The transfer itself runs in the bootloader; an accepted ENTER resets into it once the
 * reply has left (DATA_CNF or 300 ms). The link drops then and the app reconnects.
 */
static ble_status update(void *ctx, const uint8_t *req, size_t len, uint8_t *reply, size_t max, size_t *reply_len) {
    (void)ctx;
    const uint16_t vendor=(uint16_t)(DIMMER_CAN_MANUFACTURER|0x1800u|(4u<<13)); /* industry 4 (marine) */
    if(max<26u || req[0]!=(uint8_t)vendor || req[1]!=(uint8_t)(vendor>>8)) return BLE_INVALID;
    can_boot_info boot=can_runtime_boot_info();
    bool enter=false;
    size_t n=can_bridge_update(&boot,req,len,reply,&enter);
    if(!n) return BLE_INVALID;
    if(enter) { enter_pending=true; enter_at=now_ms(); }
    *reply_len=n;
    return BLE_OK;
}
static void status(void *ctx, ble_device_status *st) {
    (void)ctx;
    store_result s=dimmer_storage_status;
    uint8_t address=can_runtime_address();
    st->flags=(uint16_t)((output_stage_has_lock() ? BLE_ST_BRINGUP_LOCK : 0u) | (can_runtime_error() ? BLE_ST_CAN_ERROR : 0u) | (address<=251u ? BLE_ST_N2K_CLAIMED : 0u) |
        (store_bad(s) || store_bad(dimmer_output_storage_status) ? BLE_ST_STORAGE_ERROR : 0u));
    st->uptime_s=now_ms()/1000u; output_stage_supply(&st->vin1_mv,&st->vin2_mv); st->storage=(uint8_t)s; st->n2k_address=address;
}
/** @brief Updates the PIN capability bit (write access needs pairing). */
static void update_caps(void) {
    if(security.secflags) proto.info.capabilities|=BLE_CAP_PIN; else proto.info.capabilities&=(uint16_t)~BLE_CAP_PIN;
}
/* Only the BLE task owns this key. Yield while the lower-priority worker commits
 * and verifies it. Never acknowledge or program an uncommitted PIN. */
static store_result write_security(const settings_value *v) {
    storage_completion c;
    if(!storage_service_submit(v,++security_revision)) return STORE_NOT_READY;
    while(!storage_service_poll(SETTINGS_KEY_BLE,&c)) vTaskDelay(1);
    return c.revision==security_revision ? c.result : STORE_IO_ERROR;
}
static bool commit_security(const ble_security *next) {
    store_result r=ble_security_commit(&security,next,write_security);
    info.security_store=(uint8_t)r;
    return r==STORE_OK;
}
static ble_status set_pin(void *ctx, const char pin[6]) {
    (void)ctx;
    ble_security next=security;
    memcpy(next.pin,pin,BLE_PIN_LENGTH);
    next.unbond_pending=true;
    if(!commit_security(&next)) return BLE_STORAGE_ERROR;
    security_apply=true;
    return BLE_OK;
}
/** @brief FACTORY_RESET: runs once the reply went over the air (see run()). */
static ble_status factory_cb(void *ctx, uint8_t level) {
    (void)ctx;
    if(!storage_service_writable()) return BLE_STORAGE_ERROR;
    factory_request=level; factory_at=now_ms(); return BLE_OK;
}
static void security_get(void *ctx, uint8_t *secflags, uint8_t *bonds, bool *default_pin) {
    (void)ctx;
    *secflags=security.secflags; *bonds=info.bonds>=0 ? (uint8_t)info.bonds : 0xFFu;
    *default_pin=ble_security_pin_is_default(&security);
}
/** @brief Bootloader version from its info block, 0 if the app runs without bootloader. */
static uint32_t boot_version(void) {
    const volatile uint32_t *b=(const volatile uint32_t *)BOOT_INFO_ADDR;
    return SCB->VTOR==0x08012000u && b[0]==BOOT_INFO_MAGIC && b[2]==~b[1] && b[3]==BOOT_PRODUCT ? b[1] : 0u;
}

/* ------------------------------------------------------------------ task */

/** @brief Waits for a frame with command @p cmd (other frames are discarded). @return true if seen. */
static bool wait_frame(uint8_t cmd, uint32_t timeout_ms) {
    uint32_t start=now_ms();
    for(;;) {
        while(rx_tail!=rx_head) {
            uint8_t b=rx_buf[rx_tail&(RX_SIZE-1u)]; rx_tail++;
            if(proteus_decoder_feed(&decoder,b) && decoder.frame.cmd==cmd) return true;
        }
        if((uint32_t)(now_ms()-start)>=timeout_ms) return false;
        (void)ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(10));
    }
}
/** @brief Sets the published driver state. */
static void set_state(ble_module_state s) { taskENTER_CRITICAL(); info.state=s; taskEXIT_CRITICAL(); }
/** @brief Reads RF_SecFlags and the number of bonded devices (debug information only). */
static void read_security(void) {
    uint8_t index=PROTEUS_SETTING_SECFLAGS;
    int16_t flags=-1, bonds=-1;
    if(send_cmd(PROTEUS_CMD_GET_REQ,&index,1u) && wait_frame(PROTEUS_CMD_GET_CNF,CNF_TIMEOUT_MS) &&
       decoder.frame.length>=2u && decoder.frame.payload[0]==0u) flags=decoder.frame.payload[1];
    if(send_cmd(PROTEUS_CMD_GETBONDS_REQ,NULL,0u) && wait_frame(PROTEUS_CMD_GETBONDS_CNF,CNF_TIMEOUT_MS) &&
       decoder.frame.length>=2u && decoder.frame.payload[0]==0u) bonds=decoder.frame.payload[1];
    taskENTER_CRITICAL(); info.sec_flags=flags; info.bonds=bonds; taskEXIT_CRITICAL();
}
/** @brief Writes one module setting; the module stores it and restarts. @return status (0 = OK, -2 = no answer). */
static int16_t set_setting(uint8_t index, const uint8_t *value, size_t length) {
    uint8_t req[1u+PROTEUS_DEVICENAME_MAX]; req[0]=index; memcpy(req+1,value,length);
    if(!send_cmd(PROTEUS_CMD_SET_REQ,req,(uint16_t)(length+1u)) || !wait_frame(PROTEUS_CMD_SET_CNF,CNF_TIMEOUT_MS) || decoder.frame.length<1u) return -2;
    int16_t r=decoder.frame.payload[0];
    if(r==0) {
        if(!wait_frame(PROTEUS_CMD_STARTUP_IND,STARTUP_TIMEOUT_MS)) return -2;
        info.starts++;
    }
    return r;
}
/** @brief Reads one module setting into decoder.frame. @return true if read (payload[1..] = value). */
static bool get_setting(uint8_t index) {
    return send_cmd(PROTEUS_CMD_GET_REQ,&index,1u) && wait_frame(PROTEUS_CMD_GET_CNF,CNF_TIMEOUT_MS) &&
           decoder.frame.length>=1u && decoder.frame.payload[0]==0u;
}
/**
 * @brief Brings PIN and SecFlags of the module to the configured values (only writes differences),
 *        deletes the bonds if requested, then re-reads the security information. No link may be open.
 */
static bool apply_security(void) {
    if(!get_setting(PROTEUS_SETTING_STATICPASSKEY) || decoder.frame.length!=1u+BLE_PIN_LENGTH) return false;
    if(memcmp(decoder.frame.payload+1,security.pin,BLE_PIN_LENGTH)) {
        info.pin_result=set_setting(PROTEUS_SETTING_STATICPASSKEY,(const uint8_t *)security.pin,BLE_PIN_LENGTH);
        if(info.pin_result!=0) return false;
    }
    if(!get_setting(PROTEUS_SETTING_SECFLAGS) || decoder.frame.length<2u) return false;
    if(decoder.frame.payload[1]!=security.secflags) {
        info.secflags_result=set_setting(PROTEUS_SETTING_SECFLAGS,&security.secflags,1u);
        if(info.secflags_result!=0) return false;
    }
    if(security.unbond_pending) {
        info.unbond_result=-2;
        if(!send_cmd(PROTEUS_CMD_DELETEBONDS_REQ,NULL,0u) || !wait_frame(PROTEUS_CMD_DELETEBONDS_CNF,CNF_TIMEOUT_MS) ||
           decoder.frame.length<1u) return false;
        info.unbond_result=decoder.frame.payload[0];
        if(info.unbond_result!=0) return false;
        ble_security next=security;
        next.unbond_pending=false;
        if(!ble_security_keyed()) security=next;
        else if(!commit_security(&next)) return false;
    }
    update_caps();
    read_security();
    security_apply=false;
    return true;
}

/* The storage worker retries I/O on startup. Keep RESET asserted until the
 * result is authoritative. A terminal error requires a fresh storage boot. */
static bool load_security(void) {
    settings_value v={0};
    store_result r=storage_service_boot(SETTINGS_KEY_BLE,&v);
    info.security_store=(uint8_t)r;
    if(!ble_security_load(r,&v,&security)) return false;
    if(r!=STORE_OK) {
        extern uint32_t dimmer_factory_pin;
        uint32_t pin=dimmer_factory_pin;
        if(pin!=OTP_NONE) {
            for(unsigned i=BLE_PIN_LENGTH;i>0;--i) {
                security.pin[i-1]=(char)('0'+pin%10u);
                pin/=10u;
            }
        }
    }
    if(r!=STORE_OK) {
        if(ble_security_keyed()) {
            if(!commit_security(&security)) return false;
        } else {
            /* Unprovisioned boards can pair, but never persist plaintext. */
            security.unbond_pending=false;
        }
    }
    info.pin_default=ble_security_pin_is_default(&security);
    security_apply=true;
    update_caps();
    return true;
}
/**
 * @brief Starts the module and makes it advertise the device name.
 * @return true when the module runs with the right name.
 */
static bool module_start(void) {
    char name[DEVICE_NAME_MAX+1u];
    for(unsigned attempt=0;attempt<3u;attempt++) {
        set_state(BLE_MODULE_STARTING);
        module_reset();
        if(!wait_frame(PROTEUS_CMD_STARTUP_IND,STARTUP_TIMEOUT_MS)) continue;
        info.starts++;
        set_state(BLE_MODULE_CONFIG);
        /* Device name: wait up to 2 s for the CAN task, then use the factory name. */
        for(unsigned t=0;t<200u && !can_runtime_name(name);t++) vTaskDelay(pdMS_TO_TICKS(10));
        if(!can_runtime_name(name)) device_default_name(proto.info.serial,name);
        size_t n=strlen(name);
        uint8_t index=PROTEUS_SETTING_DEVICENAME;
        if(!send_cmd(PROTEUS_CMD_GET_REQ,&index,1u) || !wait_frame(PROTEUS_CMD_GET_CNF,CNF_TIMEOUT_MS)) continue;
        bool same=decoder.frame.length==n+1u && decoder.frame.payload[0]==0u && !memcmp(decoder.frame.payload+1,name,n);
        char current[PROTEUS_DEVICENAME_MAX+1u]={0};
        if(decoder.frame.payload[0]==0u && decoder.frame.length>=1u) {
            size_t k=decoder.frame.length-1u; if(k>PROTEUS_DEVICENAME_MAX) k=PROTEUS_DEVICENAME_MAX;
            memcpy(current,decoder.frame.payload+1,k);
        }
        memcpy(applied_name,name,n+1u); /* never retried for the same name, even if the module refuses it */
        if(!same) {
            uint8_t req[1+PROTEUS_DEVICENAME_MAX]; req[0]=index; memcpy(req+1,name,n);
            /* SET stores the name in the module flash; the module restarts afterwards. */
            if(send_cmd(PROTEUS_CMD_SET_REQ,req,(uint16_t)(n+1u)) && wait_frame(PROTEUS_CMD_SET_CNF,CNF_TIMEOUT_MS) && decoder.frame.payload[0]==0u) {
                if(!wait_frame(PROTEUS_CMD_STARTUP_IND,STARTUP_TIMEOUT_MS)) continue;
                info.starts++; memcpy(current,name,n+1u);
            }
        } else memcpy(current,name,n+1u);
        taskENTER_CRITICAL(); memcpy(info.name,current,sizeof info.name); taskEXIT_CRITICAL();
        if(!apply_security()) continue;
        set_state(BLE_MODULE_READY);
        return true;
    }
    module_off();
    set_state(BLE_MODULE_ERROR);
    return false;
}
/** @brief Handles one frame while the module runs. */
static void handle_frame(const proteus_frame *f, bool *tx_pending, uint8_t *response, size_t *response_len) {
    const uint8_t *p=f->payload;
    switch(f->cmd) {
    case PROTEUS_CMD_STARTUP_IND: /* unexpected restart of the module: all links are gone */
        info.starts++; *tx_pending=false; *response_len=0; restart_request=true; set_state(BLE_MODULE_STARTING); break;
    case PROTEUS_CMD_CONNECT_IND:
        if(f->length>=2u && p[1]==0u) { info.conn_id=p[0]; info.max_payload=PROTEUS_DEFAULT_PAYLOAD; set_state(BLE_MODULE_CONNECTED); }
        break;
    case PROTEUS_CMD_LINKOPEN_RSP:
        if(f->length>=2u && p[1]==1u) {
            info.conn_id=p[0]; set_state(BLE_MODULE_LINK_OPEN);
            ble_proto_connected(&proto,now_ms());
        } else if(f->length>=2u && p[0]==info.conn_id) set_state(BLE_MODULE_CONNECTED);
        break;
    case PROTEUS_CMD_MAXPAYLOAD_IND:
        if(f->length>=3u && p[0]==info.conn_id) {
            uint16_t m=(uint16_t)(p[1]|(uint16_t)p[2]<<8);
            info.max_payload=m>PROTEUS_MAX_RADIO_PAYLOAD ? PROTEUS_MAX_RADIO_PAYLOAD : m;
        }
        break;
    case PROTEUS_CMD_DISCONNECT_IND:
        if(f->length>=1u && p[0]==info.conn_id) { *tx_pending=false; *response_len=0; set_state(BLE_MODULE_READY); }
        break;
    case PROTEUS_CMD_SECURITY_IND: /* payload: connection id, status, level */
        if(f->length>=3u) { info.security_status=p[1]; info.security_level=p[2]; info.security_events++; }
        break;
    case PROTEUS_CMD_PASSKEY_IND:
    case PROTEUS_CMD_DISPLAY_PASSKEY_IND:
        info.passkey_events++; /* not answered: the dimmer has no keyboard/display, pairing then times out */
        break;
    case PROTEUS_CMD_TXCOMPLETE_RSP:
        tx_complete=true;
        break;
    case PROTEUS_CMD_DATA_CNF: /* accepted by the module; TXCOMPLETE_RSP follows when it was sent */
        *tx_pending=false; cnf_at=now_ms();
        if(f->length>=1u && p[0]!=0u) info.tx_dropped++;
        break;
    case PROTEUS_CMD_DATA_IND:
        /* payload: connection id, RSSI, data. One response buffer: a new request replaces an unsent response. */
        if(f->length>=4u && info.state==BLE_MODULE_LINK_OPEN && p[0]==info.conn_id) {
            info.rx_messages++;
            if(*response_len) info.tx_dropped++;
            *response_len=ble_proto_handle(&proto,p+2,f->length-2u,response+1,info.max_payload,now_ms());
        }
        break;
    default: break;
    }
}
/** @brief Sends one app message on the open link. */
static bool send_message(uint8_t *buf, size_t len) {
    buf[0]=info.conn_id; /* DATA_REQ payload: connection id, data */
    tx_complete=false;
    if(!send_cmd(PROTEUS_CMD_DATA_REQ,buf,(uint16_t)(len+1u))) { info.tx_dropped++; return false; }
    info.tx_messages++;
    return true;
}
/**
 * @brief BLE task body (priority 2).
 * @param arg Unused.
 */
static void run(void *arg) {
    (void)arg;
    uint32_t uid[3]={*(volatile uint32_t *)(UID_BASE),*(volatile uint32_t *)(UID_BASE+4u),*(volatile uint32_t *)(UID_BASE+8u)};
    ble_proto_ops ops={0,execute,state,released,current,unlock,output_config_get,set_config,get_name,set_name,get_n2k,set_n2k,status,update,
                     set_pin,factory_cb,security_get,trace_packet};
    ble_info device={DIMMER_APP_VERSION,boot_version(),device_serial(uid),
        (uint16_t)(BLE_CAP_TRACE | BLE_CAP_HW061 | BLE_CAP_CURRENT | BLE_CAP_CONFIG | (can_runtime_boot_info().boot_present ? BLE_CAP_UPDATE : 0u) |
                   (output_stage_has_lock() ? BLE_CAP_BRINGUP_LOCK : 0u))};
    ble_proto_init(&proto,&ops,&device);
    while(!load_security()) {
        set_state(BLE_MODULE_ERROR);
        vTaskDelay(pdMS_TO_TICKS(info.security_store==STORE_NOT_READY ? 10u : ERROR_RETRY_MS));
    }
    USART1->ICR=USART_ICR_ORECF|USART_ICR_FECF|USART_ICR_NECF;
    USART1->CR1|=USART_CR1_TE|USART_CR1_RE|USART_CR1_UE|USART_CR1_RXNEIE_RXFNEIE;
    NVIC_SetPriority(USART1_IRQn,configLIBRARY_LOWEST_INTERRUPT_PRIORITY);
    NVIC_EnableIRQ(USART1_IRQn);
    static uint8_t response[1u+PROTEUS_MAX_RADIO_PAYLOAD], event[1u+PROTEUS_MAX_RADIO_PAYLOAD];
    size_t response_len=0;
    bool tx_pending=false; uint32_t tx_at=0;
    for(;;) {
        if(!module_start()) { vTaskDelay(pdMS_TO_TICKS(ERROR_RETRY_MS)); continue; }
        restart_request=false;
        char name[DEVICE_NAME_MAX+1u];
        while(!restart_request) {
            while(rx_tail!=rx_head) {
                uint8_t b=rx_buf[rx_tail&(RX_SIZE-1u)]; rx_tail++;
                if(proteus_decoder_feed(&decoder,b)) handle_frame(&decoder.frame,&tx_pending,response,&response_len);
            }
            uint32_t now=now_ms();
            if(tx_pending && (uint32_t)(now-tx_at)>=CNF_TIMEOUT_MS) { tx_pending=false; info.tx_dropped++; }
            /* ENTER accepted: reset into the bootloader once its reply went over the air (TXCOMPLETE_RSP, or
             * 250 ms after DATA_CNF); DATA_CNF alone only means the module queued it. At most 1.5 s. */
            if(enter_pending && ((!response_len && !tx_pending && (tx_complete || (uint32_t)(now-cnf_at)>=250u)) ||
                                 (uint32_t)(now-enter_at)>=1500u))
                can_runtime_enter_bootloader();
            if(info.state==BLE_MODULE_LINK_OPEN && !tx_pending) {
                size_t n;
                if(response_len) { n=response_len; response_len=0; tx_pending=send_message(response,n); tx_at=now; }
                else if((n=ble_proto_poll_event(&proto,event+1,info.max_payload,now))!=0u) { tx_pending=send_message(event,n); tx_at=now; }
            }
            /* Debug console "ble unbond": delete all bonds while no link is open, then re-read the count. */
            if(unbond_request && info.state==BLE_MODULE_READY) {
                unbond_request=false;
                int16_t r=-2;
                if(send_cmd(PROTEUS_CMD_DELETEBONDS_REQ,NULL,0u) && wait_frame(PROTEUS_CMD_DELETEBONDS_CNF,CNF_TIMEOUT_MS) && decoder.frame.length>=1u)
                    r=decoder.frame.payload[0];
                taskENTER_CRITICAL(); info.unbond_result=r; taskEXIT_CRITICAL();
                read_security();
            }
            /* Debug console "ble secflags <n>" / "ble pin <digits>": stored, applied when no link is open. */
            if(secflags_request>=0) {
                ble_security next=security;
                next.secflags=(uint8_t)secflags_request; secflags_request=-1;
                if(commit_security(&next)) security_apply=true;
            }
            if(pin_request) {
                char pin[BLE_PIN_LENGTH];
                memcpy(pin,pin_requested,sizeof pin); pin_request=false;
                (void)set_pin(NULL,pin);
            }
            info.pin_default=ble_security_pin_is_default(&security);
            if(security_apply && info.state==BLE_MODULE_READY && !apply_security()) {
                module_off(); set_state(BLE_MODULE_ERROR);
                vTaskDelay(pdMS_TO_TICKS(ERROR_RETRY_MS));
                break;
            }
            /* FACTORY_RESET accepted: run once the reply went over the air (like ENTER), at most 1.5 s. */
            if(factory_request && ((!response_len && !tx_pending && (tx_complete || (uint32_t)(now-cnf_at)>=250u)) ||
                                 (uint32_t)(now-factory_at)>=1500u)) {
                info.factory_result=storage_service_factory_reset(factory_reset_keys((factory_level)factory_request)) ? 0 : -2;
                factory_request=0;
            }
            /* Name changed (NMEA 2000 or later the app): apply when no link is open (module restarts). */
            if(info.state==BLE_MODULE_READY && can_runtime_name(name) && strcmp(name,applied_name)) break;
            info.frame_errors=decoder.errors; info.uart_errors=uart_errors;
            (void)ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(10));
        }
        response_len=0; tx_pending=false;
    }
}

/* Public API: see ble_runtime.h. */
bool ble_runtime_start(void) {
    info.sec_flags=-1; info.bonds=-1; info.unbond_result=-1; info.secflags_result=-1; info.pin_result=-1; info.factory_result=-1;
    info.security_store=0xFFu;
    module_off();
    task=xTaskCreateStatic(run,"BLE",1024,NULL,2,stack,&tcb);
    return task!=NULL;
}
void ble_runtime_get_info(ble_runtime_info *out) {
    if(!out) return;
    taskENTER_CRITICAL(); *out=info; taskEXIT_CRITICAL();
}
void ble_runtime_restart(void) { restart_request=true; }
void ble_runtime_unbond(void) { unbond_request=true; }
void ble_runtime_set_secflags(uint8_t flags) { if(flags<=BLE_SECFLAGS_MAX) secflags_request=flags; }
bool ble_runtime_set_pin(const char *pin) {
    if(!pin || strlen(pin)!=BLE_PIN_LENGTH || !ble_security_pin_valid(pin,BLE_PIN_LENGTH) || pin_request) return false;
    memcpy(pin_requested,pin,BLE_PIN_LENGTH+1u); pin_request=true; return true;
}
