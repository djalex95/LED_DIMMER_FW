/**
 * @file sim_device.c
 * @brief Host simulator of the dimmer on the CAN bus for end-to-end tests of can_update.py.
 * Runs the real n2k.c and boot_proto.c/boot_image.c on a RAM flash model.
 * stdin/stdout: one frame per line, "<29-bit id hex> <data hex>".
 * Options: --image  start with a valid application image (version 0.1.0)
 *          --drop N  drop every N-th frame received from the tool (bus errors)
 *          --ble     BLE mode for ble_update.py: one hex app protocol message per line in,
 *                    the hex response (or "-") per line out; the application part uses the
 *                    real can_bridge_update(), the bootloader part the real boot_ble.c
 * The "application" only answers INFO/ENTER like can_bridge.c; resets are modelled
 * by re-initialising the node (app at address 45, bootloader at its default 40).
 */
#define _POSIX_C_SOURCE 200809L
#include "boot_proto.h"
#include "boot_ble.h"
#include "can_bridge.h"
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define VENDOR ((uint16_t)(2042u | 0x1800u | (4u << 13)))
static uint8_t flash[BOOT_FLASH_END - BOOT_FLASH_BASE];
static n2k_node node;
static boot_proto proto;
static bool app_mode, enter_pending;

/** @brief Monotonic time in ms. */
static uint32_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000u + t.tv_nsec / 1000000u);
}

/** @brief Flash model read. */
static bool read_mem(void *c, uint32_t a, void *p, size_t n)
{
    (void)c;
    if (a < BOOT_FLASH_BASE || a > BOOT_FLASH_END || n > BOOT_FLASH_END - a) return false;
    memcpy(p, flash + a - BOOT_FLASH_BASE, n);
    return true;
}

/** @brief Flash model erase with realistic page erase time. */
static bool erase_mem(void *c, uint32_t a, size_t n)
{
    (void)c;
    memset(flash + a - BOOT_FLASH_BASE, 255, n);
    struct timespec d = {0, (long)(n / BOOT_PAGE_SIZE) * 2000000L}; /* page erase time */
    nanosleep(&d, NULL);
    return true;
}

/** @brief Flash model program; refuses to write a byte twice without erase. */
static bool program(void *c, uint32_t a, const void *p, size_t n)
{
    (void)c;
    for (size_t i = 0; i < n; i++)
        if (flash[a - BOOT_FLASH_BASE + i] != 255) return false; /* ECC unit written twice */
    memcpy(flash + a - BOOT_FLASH_BASE, p, n);
    return true;
}

static const boot_io io = {NULL, read_mem, erase_mem, program};

/** @brief Writes one frame as a line on stdout. */
static bool send_frame(void *c, const n2k_frame *f)
{
    (void)c;
    printf("%08X ", (unsigned)f->id);
    for (unsigned i = 0; i < f->dlc; i++) printf("%02x", f->data[i]);
    printf("\n");
    fflush(stdout);
    return true;
}

static void put32(uint8_t *p, uint32_t v) { for (unsigned i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }

/** @brief "Application" mode: answers INFO and ENTER like can_bridge.c. */
static void app_message(const n2k_message *m)
{
    if (m->pgn != BOOT_PGN_CONTROL || m->len != 8 || m->data[2] != BOOT_SCHEMA) return;
    n2k_message r = *m;
    r.dst = m->src;
    r.data[3] |= BOOT_REPLY;
    if (m->data[3] == BOOT_OP_INFO) {
        boot_manifest man;
        bool valid = boot_image_valid(&io, &man);
        r.pgn = BOOT_PGN_DATA;
        r.len = 26;
        memset(r.data + 5, 0, 21);
        r.data[6] = BOOT_MODE_APP;
        r.data[7] = BOOT_HW_FLAGS | 1;
        put32(r.data + 8, BOOT_VERSION);
        put32(r.data + 12, valid ? man.version : 0);
        put32(r.data + 16, valid ? man.length : 0);
        put32(r.data + 20, 0xFFFFFFFFu);
        r.data[24] = 128;
    } else if (m->data[3] == BOOT_OP_ENTER) {
        r.data[5] = memcmp(m->data + 5, "UPD", 3) ? BOOT_RES_INVALID : BOOT_RES_OK;
        r.data[6] = BOOT_MODE_APP;
        r.data[7] = 0xFF;
        enter_pending = r.data[5] == BOOT_RES_OK;
    } else {
        r.data[5] = BOOT_RES_NOT_SUPPORTED;
    }
    (void)n2k_send(&node, &r);
}

/** @brief Routes addressed messages to the application model or the bootloader protocol. */
static void on_message(void *c, const n2k_message *m)
{
    (void)c;
    if (m->dst != node.address) return;
    if (m->data[0] != (uint8_t)VENDOR || m->data[1] != (uint8_t)(VENDOR >> 8)) return;
    if (app_mode) {
        app_message(m);
        return;
    }
    n2k_message reply;
    if (boot_proto_handle(&proto, m, &reply, now_ms())) (void)n2k_send(&node, &reply);
}

/** @brief Models a device reset into the application or the bootloader. */
static void reset(bool app)
{
    app_mode = app;
    enter_pending = false;
    n2k_identity id = {0};
    id.manufacturer = 2042;
    id.unique_number = 12345;
    id.device_class = 30;
    id.device_function = 140;
    id.industry = 4;
    id.proprietary = true;
    id.channels = app ? 4 : 0;
    id.dimmable_mask = app ? 15 : 0;
    n2k_settings s = {0};
    s.address = app ? 45 : 40;
    n2k_callbacks cb = {NULL, send_frame, NULL, on_message, NULL};
    if (!n2k_init(&node, &id, &s, &cb, now_ms())) exit(3);
    if (!app) boot_proto_init(&proto, &io, VENDOR, false, now_ms());
}

/** @brief BLE mode: handles one app protocol message, returns the response length. */
static size_t ble_message(const uint8_t *m, size_t n, uint8_t *out)
{
    if (!app_mode) return boot_ble_handle(&proto, 0x3FA9C21Bu, m, n, out, 244, now_ms());
    if (n < 2) return 0;
    out[0] = (uint8_t)(m[0] | 0x80u);
    out[1] = m[1];
    boot_manifest man;
    bool valid = boot_image_valid(&io, &man);
    if (m[0] == 0x01) { /* GET_INFO as the application: 4 channels, caps UPDATE */
        memset(out + 2, 0, 17);
        out[3] = 1;
        put32(out + 4, valid ? man.version : 0);
        put32(out + 8, BOOT_VERSION);
        put32(out + 12, 0x3FA9C21Bu);
        out[16] = 4;
        out[17] = 1u << 3;
        return 19;
    }
    if (m[0] != 0x30 || n < 10 || m[2] != (uint8_t)VENDOR || m[3] != (uint8_t)(VENDOR >> 8)) {
        out[2] = m[0] == 0x30 ? 1 : 5; /* INVALID / UNKNOWN_OP (other ops are not modelled) */
        return 3;
    }
    can_boot_info b = {true, BOOT_VERSION, valid ? man.version : 0, valid ? man.length : 0};
    bool enter = false;
    size_t r = can_bridge_update(&b, m + 2, n - 2, out + 3, &enter);
    out[2] = r ? 0 : 1;
    if (enter) enter_pending = true;
    return r ? 3 + r : 3;
}

/** @brief BLE mode loop (see the file comment). */
static int ble_loop(void)
{
    static char line[1024];
    static uint8_t msg[400], out[300];
    while (fgets(line, sizeof line, stdin)) {
        size_t n = 0;
        for (const char *h = line; n < sizeof msg && sscanf(h, "%2hhx", &msg[n]) == 1; h += 2) n++;
        size_t r = ble_message(msg, n, out);
        if (!r) printf("-\n");
        for (size_t i = 0; i < r; i++) printf("%02x%s", out[i], i + 1 == r ? "\n" : "");
        fflush(stdout);
        if (app_mode && enter_pending) reset(false);
        else if (!app_mode && boot_proto_should_boot(&proto, now_ms())) reset(true);
    }
    return 0;
}

/** @brief Frame loop between stdin/stdout and the node; see the file comment for options. */
int main(int argc, char **argv)
{
    unsigned drop = 0, received = 0;
    bool image = false, ble_mode = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--image")) image = true;
        else if (!strcmp(argv[i], "--ble")) ble_mode = true;
        else if (!strcmp(argv[i], "--drop") && i + 1 < argc) drop = (unsigned)atoi(argv[++i]);
    }
    memset(flash, 255, sizeof flash);
    if (image) {
        /* Install version 0.1.0 through the real update kernel. */
        static uint8_t app[3000], header[48];
        memset(app, 0xA5, sizeof app);
        put32(app, 0x20010000u);
        put32(app + 4, BOOT_APP_BASE + 9u);
        memcpy(header, "LDIM", 4);
        put32(header + 4, 1); put32(header + 8, BOOT_PRODUCT); put32(header + 12, BOOT_APP_BASE);
        put32(header + 16, 0x00000100u); put32(header + 20, BOOT_VERSION); put32(header + 24, sizeof app);
        put32(header + 28, boot_crc32(app, sizeof app)); put32(header + 32, boot_crc32(header, 32));
        boot_update u;
        boot_update_init(&u, &io);
        if (boot_update_begin(&u, header) != BOOT_OK) return 4;
        for (uint32_t off = 0; off < sizeof app; off += 128) {
            size_t n = sizeof app - off < 128 ? sizeof app - off : 128;
            if (boot_update_write(&u, off, app + off, n, boot_crc32(app + off, n)) != BOOT_OK) return 4;
        }
        if (boot_update_finish(&u) != BOOT_OK) return 4;
    }
    reset(image);
    if (ble_mode) return ble_loop();
    setvbuf(stdin, NULL, _IONBF, 0); /* poll() must see every pending line */
    char line[64];
    struct pollfd in = {0, POLLIN, 0};
    uint32_t enter_at = 0;
    for (;;) {
        if (poll(&in, 1, 1) > 0) {
            if (!fgets(line, sizeof line, stdin)) return 0;
            unsigned id;
            char hex[32] = "";
            if (sscanf(line, "%x %31s", &id, hex) >= 1) {
                n2k_frame f = {0};
                f.id = id;
                f.dlc = (uint8_t)(strlen(hex) / 2);
                for (unsigned i = 0; i < f.dlc && i < 8; i++) sscanf(hex + 2 * i, "%2hhx", &f.data[i]);
                if (!(drop && ++received % drop == 0)) n2k_receive(&node, &f, now_ms());
            }
        }
        uint32_t now = now_ms();
        n2k_poll(&node, now);
        if (app_mode && enter_pending) {
            if (!enter_at) enter_at = now | 1u;
            if (now - enter_at >= 50u) { enter_at = 0; reset(false); }
        } else if (!app_mode) {
            boot_proto_poll(&proto, now);
            if (boot_proto_should_boot(&proto, now)) reset(true);
        }
    }
}
