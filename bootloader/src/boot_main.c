/**
 * @file boot_main.c
 * @brief Bootloader entry: validate and start the application, or stay and serve the
 *        CAN update protocol (schema 2, see docs/CAN_UPDATE_PROTOCOL.md) on CAN and BLE.
 *
 * The application is always started through a fresh reset, never from a running
 * HAL/CAN state: the fast path below jumps before any peripheral is initialised.
 *
 * Update mode is entered when
 * - no valid image is stored,
 * - the application requested it via TAMP BKP0R/BKP1R (BOOT_REQUEST_UPDATE),
 * - a flash ECC error occurred (BOOT_REQUEST_ECC, set by NMI_Handler), or
 * - button BTN4 (PA7) is held LOW during reset.
 *
 * In update mode the Proteus-IV BLE module (USART1) is started as well: the schema 2
 * messages arrive tunnelled in app protocol op 0x30 (boot_ble.c, docs/BLE_APP_PROTOCOL.md).
 * The module keeps its advertised name in its own flash, so the app finds the device
 * under the same name after ENTER. CAN and BLE share one boot_proto: the first BEGIN
 * owns the session, the other transport gets BUSY.
 *
 * Debug builds (DIMMER_DEBUG_UART) print a few start lines on the debug UART
 * (USART2 TX, PA2, J11, 115200 8N1): version, boot decision and reason. The UART is
 * reset to its reset state before the application or the update mode starts.
 */
#include "boot_flash.h"
#include "boot_proto.h"
#include "boot_ble.h"
#include "device_id.h"
#include "proteus.h"
#include "can_config.h"
#include "mx_fdcan1.h"
#include "mx_rcc.h"
#include "n2k.h"
#include "n2k_stm32_hal2.h"
#include "stm32_hal.h"
#include "board_otp.h"
#include "pin_crypto.h"
#include <string.h>

/** @brief Bootloader version (0x00MMmmpp), kept in the ELF for tools and the debugger. */
__attribute__((used)) const uint32_t dimmer_bootloader_version = BOOT_VERSION;
/**
 * @brief Fixed identification block at 0x0800FFE0 (section .boot_info), read by the
 *        application (INFO) and the updater: magic "LDBT", version, ~version, reserved.
 */
__attribute__((used, section(".boot_info"))) const uint32_t dimmer_boot_info[8] = {
    BOOT_INFO_MAGIC, BOOT_VERSION, ~BOOT_VERSION, BOOT_PRODUCT,
    0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu};

/** @brief Debugger: 1 validating, 2 update mode, 3 jumping, 4 CPU fault, 5 init failure, 6 ECC reset */
volatile uint32_t dimmer_boot_state;
/** @brief Number of CAN bus-off recoveries in update mode (debugger). */
volatile uint32_t dimmer_boot_bus_offs;

/** @brief Drives @p pin of port @p p as push-pull output with level @p high (register access, no HAL). */
static void output(GPIO_TypeDef *p, unsigned pin, bool high)
{
    p->BSRR = 1u << (pin + (high ? 0 : 16));
    p->MODER = (p->MODER & ~(3u << (pin * 2))) | (1u << (pin * 2));
}

/**
 * @brief Puts all outputs into their safe state: PWM gates and channel enables off,
 *        CAN transceiver in standby, EEPROM write-protected, BLE module in reset.
 */
static void safe_outputs(void)
{
    RCC->AHB2ENR |= RCC_AHB2ENR_GPIOAEN | RCC_AHB2ENR_GPIOBEN | RCC_AHB2ENR_GPIOCEN;
    (void)RCC->AHB2ENR;
    __DSB();
    /* TIM8 PWM gates (PB3..PB6) driven LOW: PB4 resets as NJTRST with pull-up. */
    output(GPIOB, 3, false); output(GPIOB, 4, false); output(GPIOB, 5, false); output(GPIOB, 6, false);
    /* Leave buttons, ALERTs and the externally pulled-up INA301 latches untouched. */
    output(GPIOB, 14, true); output(GPIOC, 8, true); /* CAN standby, EEPROM WP */
    GPIOA->OTYPER |= 1u << 15;
    output(GPIOA, 15, false); /* BLE reset, open drain */
}

/** @brief Enables access to the TAMP backup registers (handover from the application, ECC marker). */
static void backup_access(void)
{
    RCC->APB3ENR |= RCC_APB3ENR_RTCAPBEN;
    (void)RCC->APB3ENR;
    PWR->RTCCR |= PWR_RTCCR_DRTCP;
    __DSB();
}

/**
 * @brief Reads and clears the handover request in TAMP BKP0R/BKP1R.
 * @return The request magic, or 0 if none (BKP1R must be the complement of BKP0R).
 */
static uint32_t take_request(void)
{
    backup_access();
    uint32_t magic = TAMP->BKP0R, check = TAMP->BKP1R;
    TAMP->BKP0R = 0;
    TAMP->BKP1R = 0;
    return check == ~magic ? magic : 0;
}

/** @brief Stores request @p magic in TAMP BKP0R/BKP1R and resets the MCU. */
static __attribute__((noreturn)) void reset_with(uint32_t magic)
{
    backup_access();
    TAMP->BKP0R = magic;
    TAMP->BKP1R = ~magic;
    __DSB();
    NVIC_SystemReset();
}

/**
 * @brief Starts the application: clears CONTROL/BASEPRI/FAULTMASK and stack limits,
 *        loads MSP/PSP with @p sp (r0) and branches to @p pc (r1).
 */
/* This code and the final branch must stay outside hidden pages 0..6.
 * The default option bytes select an empty HDP range (start=1, end=0).
 * A volatile extension of six pages includes page zero (RM0522 6.5.1).
 * No persistent protection options or debug policy are changed. */
#define EXIT_CODE __attribute__((section(".pin_exit"), noinline, noreturn))
static EXIT_CODE void jump_to_app(uint32_t sp, uint32_t pc);
static EXIT_CODE void seal_and_jump(uint32_t sp, uint32_t pc)
{
    if (PIN_MAILBOX->state == PIN_READY) {
        RCC->APB3ENR |= RCC_APB3ENR_SBSEN;
        (void)RCC->APB3ENR;
        __DSB();
        if ((SBS->HDPLSR & SBS_HDPLSR_HDPL) != 0x51u ||
            (FLASH->HDP1R_CUR & 0x003f003fu) != 1u) goto fail;
        FLASH->HDPEXTR = 6u;
        __DSB();
        if ((FLASH->HDPEXTR & FLASH_HDPEXTR_HDP1_EXT) != 6u) goto fail;
        SBS->HDPLCR = 0x6au;
        __DSB(); __ISB();
        if ((SBS->HDPLSR & SBS_HDPLSR_HDPL) != 0x8au) goto fail;
        SBS->HDPLCR = 0x6au;
        __DSB(); __ISB();
        if ((SBS->HDPLSR & SBS_HDPLSR_HDPL) != 0x6fu) goto fail;
    }
    jump_to_app(sp,pc);
fail:
    PIN_MAILBOX->state=0;
    dimmer_boot_state=11;
    for (;;) __WFI();
}

static bool prepare_credentials(void)
{
    uint32_t uid[3];
    for(unsigned i=0;i<3;i++) uid[i]=((const volatile uint32_t *)UID_BASE)[i];
    pin_mail m;
    bool ok=pin_prepare((const uint8_t *)PIN_PAGE,(const uint8_t *)uid,&m);
    /* Optional later provisioning on its own page, never erase the root key. */
    const uint8_t *extra=(const uint8_t *)(PIN_PAGE-0x2000u);
    uint8_t erased=255;
    for(unsigned i=0;i<16;i++) erased&=extra[i];
    if(ok && erased!=255) {
        uint8_t page[48];
        memcpy(page,(const void *)PIN_PAGE,32);
        memcpy(page+32,extra,16);
        ok=m.state==PIN_READY && m.factory==UINT32_MAX && pin_prepare(page,(const uint8_t *)uid,&m);
        pin_wipe(page,sizeof page);
    }
    *PIN_MAILBOX=m;
    pin_wipe(&m,sizeof m);
    return ok;
}

__attribute__((naked, noreturn)) static void jump_to_app(uint32_t sp __attribute__((unused)),
                                                         uint32_t pc __attribute__((unused)))
{
    __asm volatile("movs r2, #0\nmsr control, r2\nmsr basepri, r2\nmsr faultmask, r2\n"
                   "msr msplim, r2\nmsr psplim, r2\nmsr psp, r0\nmsr msp, r0\n"
                   "dsb\nisb\ncpsie i\nbx r1\n");
}

/** @brief NMI: a double ECC error resets into update mode (BOOT_REQUEST_ECC), any other NMI halts safely. */
void NMI_Handler(void)
{
    safe_outputs();
    if (FLASH->ECCDETR & FLASH_ECCDETR_ECCD) {
        /* Uncorrectable flash read (e.g. interrupted programming): never trust the
         * image again before it is erased. Reset into update mode with a marker. */
        FLASH->ECCDETR = FLASH_ECCDETR_ECCD;
        dimmer_boot_state = 6;
        reset_with(BOOT_REQUEST_ECC);
    }
    dimmer_boot_state = 4;
    for (;;) __WFI();
}

/** @brief CPU fault: safe outputs, then halt (state 4 for the debugger). */
void HardFault_Handler(void)
{
    safe_outputs();
    dimmer_boot_state = 4;
    for (;;) __WFI();
}

/** @brief 1 ms HAL time base (update mode only). */
void SysTick_Handler(void)
{
    HAL_IncTick();
}

/** @brief True if BTN4 (PA7) is held LOW: forces update mode even with a valid image. */
static bool recovery_button(void)
{
    /* Input with internal pull-up (harmless beside an external one), then settle and
       require 8 consistent LOW samples: a floating or slow pin never forces recovery. */
    GPIOA->PUPDR = (GPIOA->PUPDR & ~(3u << (7 * 2))) | (1u << (7 * 2));
    GPIOA->MODER &= ~(3u << (7 * 2));
    for (volatile uint32_t settle = 0; settle < 20000u; settle++) {}
    unsigned low = 0;
    for (unsigned i = 0; i < 8u; i++) {
        if (!(GPIOA->IDR & (1u << 7))) low++;
        for (volatile uint32_t gap = 0; gap < 2000u; gap++) {}
    }
    return low == 8u;
}

/** @brief True on the expected device: 512 KiB flash and bank swap not active. */
static bool hardware_supported(void)
{
    /* SWD station writes the board binding into the final flash quadword.
       Read from flash, never from the link-time placeholder. */
    const volatile uint32_t *flash = (const volatile uint32_t *)BOOT_INFO_ADDR;
    const volatile uint32_t *uid = (const volatile uint32_t *)UID_BASE;
    uint32_t info[8];
    for (unsigned i=0;i<8;i++) info[i]=flash[i];
    uint32_t chip[3]={uid[0],uid[1],uid[2]};
    if (!boot_identity_valid(info,chip)) return false;
    return *(volatile uint16_t *)FLASHSIZE_BASE == 512u && !(FLASH->OPTSR_CUR & FLASH_OPTSR_CUR_SWAP_BANK);
}

/** @brief Initialisation failed: ERR LED (PB10) on, halt (state 5). */
static __attribute__((noreturn)) void halt_error(void)
{
    dimmer_boot_state = 5;
    output(GPIOB, 10, true);
    for (;;) __WFI();
}

/* ---------------------------------------------------------------- debug start lines */
#if defined(DIMMER_DEBUG_UART) && DIMMER_DEBUG_UART
#if defined(DIMMER_RELEASE)
#error "DIMMER_DEBUG_UART must not be enabled in a release build"
#endif
/**
 * @brief Enables USART2 TX on PA2 (AF7), 115200 8N1 at the reset clock (SystemCoreClock,
 *        PCLK1 as kernel clock). TX only, polled, register access.
 */
static void log_start(void)
{
    RCC->APB1LENR |= RCC_APB1LENR_USART2EN;
    (void)RCC->APB1LENR;
    __DSB();
    RCC->CCIPR1 &= ~RCC_CCIPR1_USART2SEL; /* kernel clock PCLK1 (reset value) */
    GPIOA->AFR[0] = (GPIOA->AFR[0] & ~(15u << (2 * 4))) | (7u << (2 * 4));
    GPIOA->MODER = (GPIOA->MODER & ~(3u << (2 * 2))) | (2u << (2 * 2));
    USART2->BRR = (SystemCoreClock + 115200u / 2u) / 115200u;
    USART2->CR1 = USART_CR1_TE | USART_CR1_UE;
}

/** @brief Sends @p s (blocking, about 87 us per character). */
static void log_text(const char *s)
{
    for (; *s; s++) {
        for (uint32_t t = 0; !(USART2->ISR & USART_ISR_TXE_TXFNF) && t < 100000u; t++) {}
        USART2->TDR = (uint8_t)*s;
    }
}

/** @brief Sends a version 0x00MMmmpp as "MM.mm.pp". */
static void log_version(uint32_t v)
{
    char text[12];
    unsigned n = 0;
    for (int shift = 16; shift >= 0; shift -= 8) {
        unsigned part = (v >> shift) & 255u;
        if (part >= 100u) text[n++] = (char)('0' + part / 100u);
        if (part >= 10u) text[n++] = (char)('0' + part / 10u % 10u);
        text[n++] = (char)('0' + part % 10u);
        text[n++] = shift ? '.' : '\0';
    }
    log_text(text);
}

/** @brief Waits until the last character has left, then puts USART2 and PA2 back to their reset state. */
static void log_stop(void)
{
    for (uint32_t t = 0; !(USART2->ISR & USART_ISR_TC) && t < 200000u; t++) {}
    USART2->CR1 = 0;
    RCC->APB1LRSTR |= RCC_APB1LRSTR_USART2RST;
    RCC->APB1LRSTR &= ~RCC_APB1LRSTR_USART2RST;
    RCC->APB1LENR &= ~RCC_APB1LENR_USART2EN;
    GPIOA->MODER |= 3u << (2 * 2); /* analog, reset state */
    GPIOA->AFR[0] &= ~(15u << (2 * 4));
}
#else
static void log_start(void) {}
static void log_text(const char *s) { (void)s; }
static void log_version(uint32_t v) { (void)v; }
static void log_stop(void) {}
#endif

/* ---------------------------------------------------------------- update mode */

/** @brief NMEA 2000 node (address claim, product info, transport). */
static n2k_node node;
/** @brief Update protocol state. */
static boot_proto proto;

/* ---------------------------------------------------------------- BLE (Proteus-IV on USART1) */

/** @brief Time the module gets to report STARTUP_IND after reset, and retry interval, ms. */
#define BLE_STARTUP_MS 1500u
#define BLE_RETRY_MS 10000u
/** @brief Longest wait for DATA_CNF and for TXCOMPLETE_RSP of a reply, ms. */
#define BLE_CNF_MS 300u
/** @brief Longest wait before a reset until the BOOT reply went over the air, ms. */
#define BLE_LEAVE_MS 1500u

/** @brief Driver state (polled from the update loop, no interrupts). */
static struct {
    enum { BLE_OFF, BLE_STARTING, BLE_READY, BLE_LINK } state;
    uint32_t since;        /* start of the current state, ms */
    uint8_t conn;          /* connection id of the open link */
    uint16_t payload;      /* usable payload per message on the link */
    bool cnf_pending;      /* DATA_REQ sent, DATA_CNF not seen yet */
    bool air_pending;      /* DATA_CNF seen, TXCOMPLETE_RSP (sent over the air) not yet */
    uint32_t sent_at;      /* time of the last DATA_REQ */
    uint32_t serial;       /* serial number for GET_INFO */
    proteus_decoder decoder;
} ble;
/** @brief Number of frames received from and sent to the module (debugger). */
volatile uint32_t dimmer_boot_ble_rx, dimmer_boot_ble_tx;

/** @brief Sends @p n bytes on USART1 (blocking; CTS may hold the transmitter, 50 ms limit per byte). */
static void ble_write(const uint8_t *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        uint32_t start = HAL_GetTick();
        while (!(USART1->ISR & USART_ISR_TXE_TXFNF)) {
            if ((uint32_t)(HAL_GetTick() - start) > 50u) return;
        }
        USART1->TDR = b[i];
    }
}

/** @brief Encodes and sends one module command. */
static void ble_command(uint8_t cmd, const uint8_t *payload, uint16_t length)
{
    static uint8_t frame[PROTEUS_MAX_PAYLOAD + PROTEUS_OVERHEAD];
    size_t n = proteus_encode(cmd, payload, length, frame, sizeof frame);
    if (n) ble_write(frame, n);
}

/**
 * @brief USART1 (PA9 TX, PA10 RX, PA11 CTS, PA12 RTS, AF7, 115200 8N1, RTS/CTS) and module
 *        control pins: MODE_0/1 (PC11/PC12) low = command mode, UART_EN (PC10) low = on,
 *        /RESET (PA15, open drain) low for 10 ms. Register access, PCLK2 = SystemCoreClock.
 */
static void ble_start(uint32_t now)
{
    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
    (void)RCC->APB2ENR;
    __DSB();
    RCC->CCIPR1 &= ~RCC_CCIPR1_USART1SEL; /* kernel clock PCLK2 */
    USART1->CR1 = 0;
    for (unsigned pin = 9; pin <= 12; pin++) {
        GPIOA->AFR[1] = (GPIOA->AFR[1] & ~(15u << ((pin - 8u) * 4u))) | (7u << ((pin - 8u) * 4u));
        GPIOA->MODER = (GPIOA->MODER & ~(3u << (pin * 2u))) | (2u << (pin * 2u));
    }
    USART1->BRR = (SystemCoreClock + 115200u / 2u) / 115200u;
    USART1->CR3 = USART_CR3_RTSE | USART_CR3_CTSE;
    USART1->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF;
    USART1->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;
    output(GPIOC, 11, false);
    output(GPIOC, 12, false);
    output(GPIOC, 10, false);
    GPIOA->BSRR = 1u << (15 + 16); /* /RESET low (open drain, safe_outputs()) */
    HAL_Delay(10);
    GPIOA->BSRR = 1u << 15;        /* release */
    proteus_decoder_reset(&ble.decoder);
    ble.state = BLE_STARTING;
    ble.since = now;
    ble.cnf_pending = false;
}

/** @brief Handles one module frame. */
static void ble_frame(const proteus_frame *f, uint32_t now)
{
    const uint8_t *p = f->payload;
    dimmer_boot_ble_rx++;
    switch (f->cmd) {
    case PROTEUS_CMD_STARTUP_IND: /* (re)started: no link */
        ble.state = BLE_READY;
        ble.cnf_pending = false;
        break;
    case PROTEUS_CMD_CONNECT_IND: /* connection id, status; the payload size follows in MAXPAYLOAD_IND */
        if (f->length >= 2u && p[1] == 0u) {
            ble.conn = p[0];
            ble.payload = PROTEUS_DEFAULT_PAYLOAD;
        }
        break;
    case PROTEUS_CMD_LINKOPEN_RSP: /* comes after MAXPAYLOAD_IND: keep the negotiated payload */
        if (f->length >= 2u && p[1] == 1u) {
            if (p[0] != ble.conn) ble.payload = PROTEUS_DEFAULT_PAYLOAD;
            ble.conn = p[0];
            ble.state = BLE_LINK;
        }
        break;
    case PROTEUS_CMD_MAXPAYLOAD_IND:
        if (f->length >= 3u && p[0] == ble.conn) {
            uint16_t m = (uint16_t)(p[1] | (uint16_t)p[2] << 8);
            ble.payload = m > PROTEUS_MAX_RADIO_PAYLOAD ? PROTEUS_MAX_RADIO_PAYLOAD : m;
        }
        break;
    case PROTEUS_CMD_DISCONNECT_IND:
        if (ble.state == BLE_LINK) ble.state = BLE_READY;
        ble.cnf_pending = false;
        ble.air_pending = false;
        break;
    case PROTEUS_CMD_DATA_CNF: /* queued by the module; TXCOMPLETE_RSP follows once it was sent */
        ble.air_pending = ble.cnf_pending && f->length >= 1u && p[0] == 0u;
        ble.cnf_pending = false;
        ble.sent_at = now;
        break;
    case PROTEUS_CMD_TXCOMPLETE_RSP:
        ble.air_pending = false;
        break;
    case PROTEUS_CMD_DATA_IND:
        /* connection id, RSSI, message. One request at a time: the client waits for the response. */
        if (ble.state == BLE_LINK && f->length >= 4u && p[0] == ble.conn) {
            static uint8_t rsp[1u + PROTEUS_MAX_RADIO_PAYLOAD];
            size_t n = boot_ble_handle(&proto, ble.serial, p + 2, f->length - 2u, rsp + 1, ble.payload, now);
            if (n) {
                rsp[0] = ble.conn;
                ble_command(PROTEUS_CMD_DATA_REQ, rsp, (uint16_t)(n + 1u));
                dimmer_boot_ble_tx++;
                ble.cnf_pending = true;
                ble.sent_at = now;
            }
        }
        break;
    default:
        break;
    }
}

/** @brief Polls USART1 and the module start; call every loop pass. */
static void ble_poll(uint32_t now)
{
    if (ble.state == BLE_OFF) return;
    if (USART1->ISR & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE))
        USART1->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF;
    for (unsigned i = 0; i < 64u && (USART1->ISR & USART_ISR_RXNE_RXFNE); i++) {
        if (proteus_decoder_feed(&ble.decoder, (uint8_t)USART1->RDR)) ble_frame(&ble.decoder.frame, now);
    }
    if (ble.cnf_pending && (uint32_t)(now - ble.sent_at) >= BLE_CNF_MS) ble.cnf_pending = false;
    if (ble.air_pending && (uint32_t)(now - ble.sent_at) >= BLE_CNF_MS) ble.air_pending = false;
    /* Module did not start: keep CAN running, try again later. */
    if (ble.state == BLE_STARTING && (uint32_t)(now - ble.since) >= BLE_STARTUP_MS) {
        GPIOA->BSRR = 1u << (15 + 16);
        ble.state = BLE_OFF;
        ble.since = now;
    }
}
/** @brief FDCAN1 handle from mx_fdcan1_init(). */
static hal_fdcan_handle_t *can;

/** @brief n2k callback: sends one CAN frame. */
static bool send_frame(void *ctx, const n2k_frame *f)
{
    (void)ctx;
    return n2k_hal2_send(can, f);
}

/** @brief n2k callback: cancels pending transmissions (address change). */
static bool cancel_tx(void *ctx)
{
    (void)ctx;
    return n2k_hal2_cancel(can);
}

/** @brief n2k callback: passes addressed messages to the update protocol and sends the reply. */
static void on_message(void *ctx, const n2k_message *m)
{
    (void)ctx;
    n2k_message reply;
    if (m->dst != node.address) return; /* addressed protocol only, never broadcast */
    if (m->src == BOOT_BLE_SOURCE) return; /* reserved for the BLE client */
    if (boot_proto_handle(&proto, m, &reply, HAL_GetTick())) (void)n2k_send(&node, &reply);
}

/** @brief True when no frame is queued in the node or pending in the CAN controller. */
static bool tx_idle(void)
{
    /* Not HAL_FDCAN_TX_BUFFER_ALL: HAL2 reports that as pending only if all buffers are,
     * so the BOOT reply was cut off by the reset (seen 14.12.2026). */
    return node.tx_count == 0 && !n2k_hal2_tx_pending(can);
}

/** @brief Initialises and starts FDCAN1 and enables the transceiver. */
static bool start_can(void)
{
    can = mx_fdcan1_init();
    if (!can || HAL_FDCAN_Start(can) != HAL_OK) return false;
    GPIOB->BSRR = 1u << (14 + 16); /* CAN_STBY low: normal operation */
    return true;
}

/**
 * @brief Fills the NMEA 2000 identity of the bootloader.
 *
 * Uses the same NAME (manufacturer, unique number from the UID hash) as the
 * application, so the updater finds the device again after ENTER.
 */
static void identity(n2k_identity *i)
{
    memset(i, 0, sizeof *i);
    /* Same NAME as the application (same UID hash), so the updater finds the device again. */
    i->manufacturer = DIMMER_CAN_MANUFACTURER;
    i->unique_number = DIMMER_CAN_UNIQUE_NUMBER;
    uint32_t uid[3] = {*(volatile uint32_t *)(UID_BASE), *(volatile uint32_t *)(UID_BASE + 4u),
                       *(volatile uint32_t *)(UID_BASE + 8u)};
    /* Exactly as can_runtime.c: unique number from the serial number (device_id.h). An own
     * hash here gave a different NAME, so can_update.py lost the device after ENTER. */
    if (i->unique_number == 0) i->unique_number = device_n2k_unique(device_serial(uid));
    static const char hex[] = "0123456789ABCDEF";
    for (unsigned w = 0; w < 3; w++)
        for (unsigned d = 0; d < 8; d++) i->serial[w * 8 + d] = hex[(uid[w] >> (28 - 4 * d)) & 15u];
    i->product_code = 1;
    i->load_equivalency = DIMMER_N2K_LEN;
    i->device_class = 30;
    i->device_function = 140;
    i->industry = 4;
    i->channels = 0;
    i->heartbeat_ms = 60000;
    i->proprietary = true;
    strcpy(i->model, "CAN LED Dimmer Bootloader");
    strcpy(i->software, "boot " DIMMER_BOOT_VERSION_TEXT);
    strcpy(i->model_version, "STM32C552RET6");
}

/**
 * @brief Update mode main loop: HAL, clock and CAN init, then serve the update protocol
 *        until a valid image should be started (via reset).
 *
 * Handles CAN bus-off (restart after 1 s), drives the status LEDs and leaves
 * by reset once boot_proto_should_boot() is true.
 * @param ecc_fault Entered after a flash ECC error: the stored image is not trusted.
 */
static __attribute__((noreturn)) void update_mode(bool ecc_fault)
{
    dimmer_boot_state = 2;
    output(GPIOB, 15, false);
    /* ERR LED D22 (PB10) must be configured as output here; the LED loop below only
     * writes BSRR, so without this the LED stays dark in update mode (fixed in 1.2.2). */
    output(GPIOB, 10, false);
    if (HAL_Init() != HAL_OK || mx_rcc_init() != SYSTEM_OK) halt_error();
    boot_io io;
    if (!boot_flash_init(&io) || !start_can()) halt_error();

    n2k_identity id;
    identity(&id);
    n2k_settings settings = {0};
    settings.address = DIMMER_CAN_PREFERRED_ADDRESS;
    strcpy(settings.description1, "LED Dimmer");
    strcpy(settings.description2, "bootloader");
    n2k_callbacks cb = {NULL, send_frame, NULL, on_message, cancel_tx};
    uint16_t vendor = (uint16_t)(id.manufacturer | 0x1800u | ((uint16_t)id.industry << 13));
    boot_proto_init(&proto, &io, vendor, ecc_fault, HAL_GetTick());
    if (!n2k_init(&node, &id, &settings, &cb, HAL_GetTick())) halt_error();
    uint32_t uid[3] = {*(volatile uint32_t *)(UID_BASE), *(volatile uint32_t *)(UID_BASE + 4u),
                       *(volatile uint32_t *)(UID_BASE + 8u)};
    ble.serial = device_serial(uid);
    ble_start(HAL_GetTick());

    uint32_t leaving = 0;
    bool leave = false;
    for (;;) {
        uint32_t now = HAL_GetTick();
        hal_fdcan_protocol_status_t status;
        if (HAL_FDCAN_GetProtocolStatus(can, &status) == HAL_OK && status.bus_off == HAL_FDCAN_BUS_OFF_FLAG_SET) {
            dimmer_boot_bus_offs++;
            GPIOB->BSRR = 1u << 14;
            (void)HAL_FDCAN_Stop(can);
            mx_fdcan1_deinit();
            HAL_Delay(1000);
            if (!start_can()) halt_error();
            n2k_restart_claim(&node);
            continue;
        }
        n2k_frame f;
        for (unsigned i = 0; i < 32 && n2k_hal2_receive(can, &f); i++) n2k_receive(&node, &f, HAL_GetTick());
        now = HAL_GetTick(); /* requests above may carry a newer tick (flash writes take ms) */
        ble_poll(now);
        if (ble.state == BLE_OFF && (uint32_t)(now - ble.since) >= BLE_RETRY_MS) ble_start(now);
        boot_proto_poll(&proto, now);
        n2k_poll(&node, now);

        /* LEDs: ERR on while no valid image exists; heartbeat LED double blink = bootloader,
         * fast blink = transfer running. */
        boot_mode mode = boot_proto_mode(&proto);
        GPIOB->BSRR = proto.image_valid ? 1u << (10 + 16) : 1u << 10;
        uint32_t phase = now % 1000u;
        bool on = mode == BOOT_MODE_UPDATE ? (now % 100u) < 50u : (phase < 80u || (phase >= 200u && phase < 280u));
        GPIOB->BSRR = on ? 1u << 15 : 1u << (15 + 16);

        if (!leave && boot_proto_should_boot(&proto, now)) {
            leave = true;
            leaving = now;
        }
        /* Let the BOOT reply leave the CAN controller and go over the air via BLE (max. 1.5 s), then restart cleanly. */
        if (leave && ((tx_idle() && !ble.cnf_pending && !ble.air_pending) || (uint32_t)(now - leaving) >= BLE_LEAVE_MS)) {
            GPIOB->BSRR = 1u << 14;
            NVIC_SystemReset();
        }
    }
}

/**
 * @brief Boot decision directly after reset.
 *
 * Starts a valid application without touching any peripheral except GPIO (debug
 * builds: also USART2 for the start lines, reset again before the jump),
 * otherwise enters update_mode(). Does not return.
 */
int main(void)
{
    safe_outputs();
    uint32_t pin;
    dimmer_boot_state = 7; /* reading OTP */
    uint32_t revision = board_identity(&pin);
    if (revision && revision != OTP_DIMMER_REV) {
        dimmer_boot_state = revision == OTP_NONE ? 8u : 9u;
        for (;;) __WFI();
    }
    dimmer_boot_state = 1;
    log_start();
    log_text("\r\nLED-Dimmer Bootloader " DIMMER_BOOT_VERSION_TEXT "\r\n");
    /* Boot only directly after hardware reset, before HAL/RTOS/peripheral setup.
       BTN4 held LOW forces update mode; the application can ask for it once via TAMP. */
    uint32_t request = take_request();
    bool recovery = recovery_button();
    boot_io io;
    boot_flash_read_only(&io);
    if (!hardware_supported()) {
        log_text("Invalid board binding, flash size or SWAP_BANK -> halt\r\n");
        log_stop();
        halt_error();
    }
    boot_manifest manifest;
    bool valid = !recovery && request == 0 && boot_image_valid(&io, &manifest);
    if (valid) {
        log_text("App ");
        log_version(manifest.version);
        log_text(" valid -> start\r\n");
        log_stop();
        __disable_irq();
        SysTick->CTRL = 0; SysTick->LOAD = 0; SysTick->VAL = 0;
        for (unsigned i = 0; i < sizeof NVIC->ICER / sizeof NVIC->ICER[0]; i++) {
            NVIC->ICER[i] = 0xffffffffu;
            NVIC->ICPR[i] = 0xffffffffu;
        }
        SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;
        if (!prepare_credentials()) { dimmer_boot_state=10; for (;;) __WFI(); }
        SCB->VTOR = BOOT_APP_BASE;
        __DSB(); __ISB();

        dimmer_boot_state = 3;
        seal_and_jump(*(volatile uint32_t *)BOOT_APP_BASE, *(volatile uint32_t *)(BOOT_APP_BASE + 4));
    }
    log_text(recovery ? "button BTN4 pressed" : request == BOOT_REQUEST_ECC ? "flash ECC error"
             : request ? "update request from app" : "no valid app image");
    log_text(" -> update mode (CAN, BLE)\r\n");
    log_stop();
    update_mode(request == BOOT_REQUEST_ECC);
}

/* CMSIS __cmsis_start already copied .data and cleared .bss. No constructors,
   heap, stdio or operating-system calls are used by this boot-stage binary. */
/** @brief Reset entry called by the CMSIS startup code; replaces the C library start-up. */
__attribute__((noreturn)) void _start(void) { (void)main(); for (;;) __WFI(); }
