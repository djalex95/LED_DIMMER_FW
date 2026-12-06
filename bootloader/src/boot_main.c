/**
 * @file boot_main.c
 * @brief Bootloader entry: validate and start the application, or stay and serve the
 *        CAN update protocol (schema 2, see docs/CAN_UPDATE_PROTOCOL.md).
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
 * Debug builds (DIMMER_DEBUG_UART) print a few start lines on the debug UART
 * (USART2 TX, PA2, J11, 115200 8N1): version, boot decision and reason. The UART is
 * reset to its reset state before the application or the update mode starts.
 */
#include "boot_flash.h"
#include "boot_proto.h"
#include "can_config.h"
#include "mx_fdcan1.h"
#include "mx_rcc.h"
#include "n2k.h"
#include "n2k_stm32_hal2.h"
#include "stm32_hal.h"
#include <string.h>

/** @brief Bootloader version (0x00MMmmpp), kept in the ELF for tools and the debugger. */
__attribute__((used)) const uint32_t dimmer_bootloader_version = BOOT_VERSION;
/**
 * @brief Fixed identification block at 0x0800FFE0 (section .boot_info), read by the
 *        application (INFO) and the updater: magic "LDBT", version, ~version, reserved.
 */
__attribute__((used, section(".boot_info"))) const uint32_t dimmer_boot_info[8] = {
    BOOT_INFO_MAGIC, BOOT_VERSION, ~BOOT_VERSION, 0xFFFFFFFFu,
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
    RCC->AHB2ENR |= RCC_AHB2ENR_GPIOAEN | RCC_AHB2ENR_GPIOBEN | RCC_AHB2ENR_GPIOCEN | RCC_AHB2ENR_GPIOEEN;
    (void)RCC->AHB2ENR;
    __DSB();
    /* TIM8 PWM gates (PB3..PB6) driven LOW: PB4 resets as NJTRST with pull-up. */
    output(GPIOB, 3, false); output(GPIOB, 4, false); output(GPIOB, 5, false); output(GPIOB, 6, false);
    output(GPIOB, 7, false); output(GPIOB, 8, false); output(GPIOB, 9, false);
    output(GPIOC, 13, false); output(GPIOC, 14, false); output(GPIOE, 2, false);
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
    if (boot_proto_handle(&proto, m, &reply, HAL_GetTick())) (void)n2k_send(&node, &reply);
}

/** @brief True when no frame is queued in the node or pending in the CAN controller. */
static bool tx_idle(void)
{
    return node.tx_count == 0 &&
           HAL_FDCAN_GetTxBufferMessageStatus(can, HAL_FDCAN_TX_BUFFER_ALL) == HAL_FDCAN_TX_BUFFER_NOT_PENDING;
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
    if (i->unique_number == 0) {
        uint32_t hash = 2166136261u;
        for (unsigned w = 0; w < 3; w++)
            for (unsigned b = 0; b < 4; b++) hash = (hash ^ ((uid[w] >> (b * 8)) & 255u)) * 16777619u;
        i->unique_number = hash & 0x1fffffu;
    }
    static const char hex[] = "0123456789ABCDEF";
    for (unsigned w = 0; w < 3; w++)
        for (unsigned d = 0; d < 8; d++) i->serial[w * 8 + d] = hex[(uid[w] >> (28 - 4 * d)) & 15u];
    i->product_code = 1;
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
        /* Let the BOOT reply leave the controller (max. 200 ms), then restart cleanly. */
        if (leave && (tx_idle() || (uint32_t)(now - leaving) >= 200u)) {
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
        log_text("Hardware nicht unterstuetzt (Flashgroesse/SWAP_BANK) -> Halt\r\n");
        log_stop();
        halt_error();
    }
    boot_manifest manifest;
    bool valid = !recovery && request == 0 && boot_image_valid(&io, &manifest);
    if (valid) {
        log_text("App ");
        log_version(manifest.version);
        log_text(" gueltig -> Start\r\n");
        log_stop();
        __disable_irq();
        SysTick->CTRL = 0; SysTick->LOAD = 0; SysTick->VAL = 0;
        for (unsigned i = 0; i < sizeof NVIC->ICER / sizeof NVIC->ICER[0]; i++) {
            NVIC->ICER[i] = 0xffffffffu;
            NVIC->ICPR[i] = 0xffffffffu;
        }
        SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;
        SCB->VTOR = BOOT_APP_BASE;
        __DSB(); __ISB();
        dimmer_boot_state = 3;
        jump_to_app(*(volatile uint32_t *)BOOT_APP_BASE, *(volatile uint32_t *)(BOOT_APP_BASE + 4));
    }
    log_text(recovery ? "Taster BTN4 gedrueckt" : request == BOOT_REQUEST_ECC ? "Flash-ECC-Fehler"
             : request ? "Update-Anforderung der App" : "kein gueltiges App-Image");
    log_text(" -> Update-Modus (CAN)\r\n");
    log_stop();
    update_mode(request == BOOT_REQUEST_ECC);
}

/* CMSIS __cmsis_start already copied .data and cleared .bss. No constructors,
   heap, stdio or operating-system calls are used by this boot-stage binary. */
/** @brief Reset entry called by the CMSIS startup code; replaces the C library start-up. */
__attribute__((noreturn)) void _start(void) { (void)main(); for (;;) __WFI(); }
