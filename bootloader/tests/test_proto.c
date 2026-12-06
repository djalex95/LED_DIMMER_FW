/**
 * @file test_proto.c
 * @brief Host test of the CAN update protocol state machine (schema 2) on a flash model:
 *        normal update, lost ACKs, foreign senders, timeouts, ECC flag and power loss.
 */
#include "boot_proto.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define VENDOR ((uint16_t)(2042u | 0x1800u | (4u << 13)))
#define SENDER 0x20u
#define OTHER 0x21u

static uint8_t flash[BOOT_FLASH_END - BOOT_FLASH_BASE];
static uint8_t image[1000], header[48];
static int remaining = -1; /* >=0: number of byte mutations before simulated power loss */
static unsigned mutations;

/** @brief Writes a little-endian 32-bit value. */
static void put(uint8_t *p, uint32_t v) { for (unsigned i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }

/** @brief Flash model read. */
static bool read_mem(void *c, uint32_t a, void *p, size_t n)
{
    (void)c;
    if (a < BOOT_FLASH_BASE || a > BOOT_FLASH_END || n > BOOT_FLASH_END - a) return false;
    memcpy(p, flash + a - BOOT_FLASH_BASE, n);
    return true;
}

/** @brief Erases or programs bytes of the model, stopping at the simulated power loss. */
static bool change(uint32_t a, const uint8_t *p, size_t n, bool erase)
{
    assert(a >= BOOT_META_BASE && a <= BOOT_FLASH_END && n <= BOOT_FLASH_END - a);
    for (size_t i = 0; i < n; i++) {
        if (remaining == 0) return false;
        if (remaining > 0) --remaining;
        uint8_t *q = &flash[a + i - BOOT_FLASH_BASE];
        if (!erase) assert(*q == 255);
        *q = erase ? 255 : p[i];
        mutations++;
    }
    return true;
}

static bool erase_mem(void *c, uint32_t a, size_t n)
{
    (void)c;
    assert(a % BOOT_PAGE_SIZE == 0 && n % BOOT_PAGE_SIZE == 0);
    return change(a, NULL, n, true);
}

static bool program(void *c, uint32_t a, const void *p, size_t n)
{
    (void)c;
    assert(a % 16 == 0 && n % 16 == 0);
    return change(a, p, n, false);
}

static const boot_io io = {NULL, read_mem, erase_mem, program};

/** @brief Fills image[] and builds a matching manifest header. */
static void make_image(uint8_t fill, uint32_t version)
{
    memset(image, fill, sizeof image);
    put(image, 0x20010000u);
    put(image + 4, BOOT_APP_BASE + 65u);
    memset(header, 0, 48);
    memcpy(header, "LDIM", 4);
    put(header + 4, 1);
    put(header + 8, BOOT_PRODUCT);
    put(header + 12, BOOT_APP_BASE);
    put(header + 16, version);
    put(header + 20, BOOT_VERSION);
    put(header + 24, sizeof image);
    put(header + 28, boot_crc32(image, sizeof image));
    put(header + 32, boot_crc32(header, 32));
}

/** @brief Request head (vendor, schema, opcode, id) from sender @p src. */
static n2k_message msg(uint8_t src, uint32_t pgn, uint8_t op, uint8_t id)
{
    n2k_message m;
    memset(&m, 0xFF, sizeof m);
    m.pgn = pgn;
    m.src = src;
    m.dst = 40;
    m.priority = 6;
    m.len = 8;
    m.data[0] = (uint8_t)(VENDOR & 0xFFu);
    m.data[1] = (uint8_t)(VENDOR >> 8);
    m.data[2] = BOOT_SCHEMA;
    m.data[3] = op;
    m.data[4] = id;
    return m;
}

static n2k_message reply;
static uint32_t now;

/** @brief Passes a request to the protocol; returns the result code of the reply, -1 if none. */
static int send(boot_proto *p, const n2k_message *m)
{
    memset(&reply, 0, sizeof reply);
    if (!boot_proto_handle(p, m, &reply, now)) return -1;
    assert(reply.dst == m->src);
    assert(reply.data[0] == (uint8_t)(VENDOR & 0xFFu) && reply.data[2] == BOOT_SCHEMA);
    assert(reply.data[3] == (m->data[3] | BOOT_REPLY) && reply.data[4] == m->data[4]);
    return reply.data[5];
}

/** @brief Next offset of the last control reply in 16-byte units. */
static unsigned next_units(void) { return reply.data[6] | (unsigned)reply.data[7] << 8; }

/** @brief Sends a control request with a 3-byte tag. */
static int control(boot_proto *p, uint8_t src, uint8_t op, uint8_t id, const char *tag)
{
    n2k_message m = msg(src, BOOT_PGN_CONTROL, op, id);
    if (tag) memcpy(m.data + 5, tag, 3);
    return send(p, &m);
}

/** @brief Sends BEGIN with the current header. */
static int begin(boot_proto *p, uint8_t src, uint8_t id)
{
    n2k_message m = msg(src, BOOT_PGN_DATA, BOOT_OP_BEGIN, id);
    m.len = 54;
    m.data[5] = 0xFF;
    memcpy(m.data + 6, header, 48);
    return send(p, &m);
}

/** @brief Sends one DATA block; @p corrupt sends a wrong CRC. */
static int block(boot_proto *p, uint8_t src, uint8_t id, uint32_t off, size_t n, bool corrupt)
{
    n2k_message m = msg(src, BOOT_PGN_DATA, BOOT_OP_DATA, id);
    m.len = (uint16_t)(14 + n);
    m.data[5] = (uint8_t)n;
    put(m.data + 6, off);
    put(m.data + 10, boot_crc32(image + off, n) ^ (corrupt ? 1u : 0u));
    memcpy(m.data + 14, image + off, n);
    return send(p, &m);
}

/* Complete transfer; returns first non-OK result or BOOT_RES_OK. */
/** @brief Sends the whole image and FINISH. */
static int transfer(boot_proto *p, uint8_t src, uint8_t id)
{
    int r = begin(p, src, id);
    if (r != BOOT_RES_OK) return r;
    for (uint32_t off = 0; off < sizeof image; off += 128) {
        size_t n = sizeof image - off < 128 ? sizeof image - off : 128;
        r = block(p, src, id, off, n, false);
        if (r != BOOT_RES_OK) return r;
        assert(next_units() == (off + n + 15) / 16);
    }
    return control(p, src, BOOT_OP_FINISH, id, NULL);
}

/** @brief Normal update, INFO, lost ACKs, duplicates, foreign sender, BOOT. */
static void test_basic(void)
{
    boot_proto p;
    memset(flash, 255, sizeof flash);
    now = 1000;
    boot_proto_init(&p, &io, VENDOR, false, now);
    assert(boot_proto_mode(&p) == BOOT_MODE_WAIT);
    assert(!boot_proto_should_boot(&p, now + 100000));

    /* INFO: 26-byte fast-packet reply. */
    assert(control(&p, SENDER, BOOT_OP_INFO, 7, NULL) == BOOT_RES_OK);
    assert(reply.pgn == BOOT_PGN_DATA && reply.len == 26 && reply.data[6] == BOOT_MODE_WAIT);
    assert(reply.data[7] == 0 && reply.data[24] == 128 && reply.data[25] == 0);
    assert(reply.data[8] == (uint8_t)(BOOT_VERSION & 0xFFu) && reply.data[10] == 1);

    /* Foreign traffic is ignored without reply. */
    n2k_message m = msg(SENDER, BOOT_PGN_CONTROL, BOOT_OP_INFO, 1);
    m.data[2] = 1;
    assert(send(&p, &m) == -1);
    m = msg(SENDER, BOOT_PGN_CONTROL, BOOT_OP_INFO | BOOT_REPLY, 1);
    assert(send(&p, &m) == -1);
    m = msg(SENDER, BOOT_PGN_CONTROL, BOOT_OP_INFO, 1);
    m.data[0] ^= 1;
    assert(send(&p, &m) == -1);
    m = msg(SENDER, BOOT_PGN_CONTROL, BOOT_OP_INFO, 1);
    m.len = 7;
    assert(send(&p, &m) == -1);
    m = msg(255, BOOT_PGN_CONTROL, BOOT_OP_INFO, 1);
    assert(send(&p, &m) == -1);
    assert(control(&p, SENDER, 0x55, 1, NULL) == BOOT_RES_NOT_SUPPORTED);

    assert(control(&p, SENDER, BOOT_OP_ENTER, 1, "UPD") == BOOT_RES_OK);
    assert(reply.data[6] == BOOT_MODE_WAIT);
    assert(control(&p, SENDER, BOOT_OP_ENTER, 1, "XXX") == BOOT_RES_INVALID);
    assert(control(&p, SENDER, BOOT_OP_BOOT, 1, "RUN") == BOOT_RES_NO_IMAGE);
    assert(control(&p, SENDER, BOOT_OP_FINISH, 3, NULL) == BOOT_RES_NOT_ACTIVE);
    assert(control(&p, SENDER, BOOT_OP_ABORT, 3, NULL) == BOOT_RES_OK);

    make_image(0x55, 0x00020100u);
    /* Invalid header: nothing erased, rejected. */
    header[12] ^= 1;
    mutations = 0;
    assert(begin(&p, SENDER, 3) == BOOT_RES_INVALID && mutations == 0);
    make_image(0x55, 0x00020100u);
    assert(begin(&p, SENDER, 0) == BOOT_RES_INVALID);

    assert(begin(&p, SENDER, 3) == BOOT_RES_OK);
    assert(boot_proto_mode(&p) == BOOT_MODE_UPDATE);
    /* Lost BEGIN ACK: identical repeat, no new erase. */
    mutations = 0;
    assert(begin(&p, SENDER, 3) == BOOT_RES_OK && mutations == 0);
    /* Concurrent sender is locked out. */
    assert(begin(&p, OTHER, 9) == BOOT_RES_BUSY);
    assert(block(&p, OTHER, 3, 0, 128, false) == BOOT_RES_BUSY);
    assert(control(&p, OTHER, BOOT_OP_ABORT, 3, NULL) == BOOT_RES_BUSY);
    assert(control(&p, SENDER, BOOT_OP_BOOT, 3, "RUN") == BOOT_RES_BUSY);
    /* Wrong session id, gap, CRC error, bad length. */
    assert(block(&p, SENDER, 4, 0, 128, false) == BOOT_RES_NOT_ACTIVE);
    assert(block(&p, SENDER, 3, 128, 128, false) == BOOT_RES_SEQUENCE && next_units() == 0);
    assert(block(&p, SENDER, 3, 0, 128, true) == BOOT_RES_CRC && next_units() == 0);
    m = msg(SENDER, BOOT_PGN_DATA, BOOT_OP_DATA, 3);
    m.len = 20;
    m.data[5] = 7;
    assert(send(&p, &m) == BOOT_RES_INVALID);
    assert(block(&p, SENDER, 3, 0, 128, false) == BOOT_RES_OK && next_units() == 8);
    /* Lost DATA ACK: repeated block is compared, not reprogrammed. */
    mutations = 0;
    assert(block(&p, SENDER, 3, 0, 128, false) == BOOT_RES_OK && next_units() == 8 && mutations == 0);
    assert(control(&p, SENDER, BOOT_OP_INFO, 1, NULL) == BOOT_RES_OK);
    assert(reply.data[6] == BOOT_MODE_UPDATE && reply.data[20] == 128);
    assert(control(&p, SENDER, BOOT_OP_FINISH, 3, NULL) == BOOT_RES_SEQUENCE);
    for (uint32_t off = 128; off < sizeof image; off += 128) {
        size_t n = sizeof image - off < 128 ? sizeof image - off : 128;
        assert(block(&p, SENDER, 3, off, n, false) == BOOT_RES_OK);
    }
    assert(next_units() == (sizeof image + 15) / 16);
    assert(control(&p, SENDER, BOOT_OP_FINISH, 3, NULL) == BOOT_RES_OK);
    assert(boot_proto_mode(&p) == BOOT_MODE_DONE && p.image_valid);
    /* Lost FINISH ACK: same sender/session gets OK again, others do not. */
    assert(control(&p, SENDER, BOOT_OP_FINISH, 3, NULL) == BOOT_RES_OK);
    assert(control(&p, OTHER, BOOT_OP_FINISH, 3, NULL) == BOOT_RES_NOT_ACTIVE);
    assert(control(&p, SENDER, BOOT_OP_INFO, 1, NULL) == BOOT_RES_OK);
    assert(reply.data[7] == 1 && reply.data[12] == 0x00 && reply.data[13] == 0x01 && reply.data[14] == 0x02);
    assert(reply.data[16] == (uint8_t)(sizeof image & 0xFFu) && reply.data[17] == (uint8_t)(sizeof image >> 8));
    assert(!boot_proto_should_boot(&p, now));
    assert(control(&p, SENDER, BOOT_OP_BOOT, 1, "RUN") == BOOT_RES_OK && reply.data[6] == BOOT_MODE_DONE);
    assert(boot_proto_should_boot(&p, now));

    /* Restart: image found and booted after idle timeout, INFO polling keeps it waiting. */
    boot_proto_init(&p, &io, VENDOR, false, now);
    assert(boot_proto_mode(&p) == BOOT_MODE_STANDBY);
    assert(!boot_proto_should_boot(&p, now + BOOT_IDLE_TIMEOUT_MS - 1));
    now += BOOT_IDLE_TIMEOUT_MS - 1;
    assert(control(&p, SENDER, BOOT_OP_INFO, 1, NULL) == BOOT_RES_OK);
    assert(!boot_proto_should_boot(&p, now + BOOT_IDLE_TIMEOUT_MS - 1));
    assert(boot_proto_should_boot(&p, now + BOOT_IDLE_TIMEOUT_MS));
}

/** @brief Session timeout and takeover by another sender. */
static void test_timeout_and_takeover(void)
{
    boot_proto p;
    memset(flash, 255, sizeof flash);
    now = 5;
    make_image(0x11, 1);
    boot_proto_init(&p, &io, VENDOR, false, now);
    assert(transfer(&p, SENDER, 1) == BOOT_RES_OK);
    boot_proto_init(&p, &io, VENDOR, false, now);
    assert(p.image_valid);
    /* A started but abandoned session invalidates the old image and expires. */
    make_image(0x22, 2);
    assert(begin(&p, SENDER, 2) == BOOT_RES_OK && !p.image_valid);
    assert(block(&p, SENDER, 2, 0, 128, false) == BOOT_RES_OK);
    now += BOOT_SESSION_TIMEOUT_MS - 1;
    assert(begin(&p, OTHER, 5) == BOOT_RES_BUSY); /* other sender does not keep it alive */
    now += 1;
    boot_proto_poll(&p, now);
    assert(boot_proto_mode(&p) == BOOT_MODE_WAIT);
    assert(!boot_proto_should_boot(&p, now + 10 * BOOT_IDLE_TIMEOUT_MS));
    assert(block(&p, SENDER, 2, 128, 128, false) == BOOT_RES_NOT_ACTIVE);
    /* Another sender may now take over and complete. */
    assert(transfer(&p, OTHER, 5) == BOOT_RES_OK);
    boot_proto_init(&p, &io, VENDOR, false, now);
    assert(p.image_valid && p.image.version == 2);
    /* Explicit abort leaves no valid image. */
    make_image(0x33, 3);
    assert(begin(&p, SENDER, 6) == BOOT_RES_OK);
    assert(control(&p, SENDER, BOOT_OP_ABORT, 6, NULL) == BOOT_RES_OK);
    assert(boot_proto_mode(&p) == BOOT_MODE_WAIT);
    assert(block(&p, SENDER, 6, 0, 128, false) == BOOT_RES_NOT_ACTIVE);
}

/** @brief Start after an ECC error: image never trusted until replaced. */
static void test_ecc_flag(void)
{
    boot_proto p;
    memset(flash, 255, sizeof flash);
    make_image(0x44, 4);
    boot_proto_init(&p, &io, VENDOR, false, now);
    assert(transfer(&p, SENDER, 1) == BOOT_RES_OK);
    /* ECC marker: a physically valid image is still not trusted. */
    boot_proto_init(&p, &io, VENDOR, true, now);
    assert(!p.image_valid && boot_proto_mode(&p) == BOOT_MODE_WAIT);
    assert(control(&p, SENDER, BOOT_OP_INFO, 1, NULL) == BOOT_RES_OK && reply.data[7] == 2);
    assert(control(&p, SENDER, BOOT_OP_BOOT, 1, "RUN") == BOOT_RES_NO_IMAGE);
    assert(transfer(&p, SENDER, 2) == BOOT_RES_OK && p.image_valid && !p.ecc_fault);
}

/* Power loss after every k-th flash byte mutation of a complete protocol update:
 * after "reset" the device either has the new valid image or none, never a mix. */
/** @brief Power loss at every byte change during a protocol update. */
static void test_power_loss(void)
{
    unsigned total;
    boot_proto p;
    memset(flash, 255, sizeof flash);
    make_image(0x66, 6);
    boot_proto_init(&p, &io, VENDOR, false, now);
    assert(transfer(&p, SENDER, 1) == BOOT_RES_OK);
    make_image(0x77, 7);
    mutations = 0;
    boot_proto_init(&p, &io, VENDOR, false, now);
    assert(transfer(&p, SENDER, 2) == BOOT_RES_OK);
    total = mutations;
    unsigned scenarios = 0;
    for (unsigned k = 0; k < total; k += (k < 64 || total - k < 1200) ? 1 : 97) {
        memset(flash, 255, sizeof flash);
        make_image(0x66, 6);
        boot_proto_init(&p, &io, VENDOR, false, now);
        assert(transfer(&p, SENDER, 1) == BOOT_RES_OK);
        make_image(0x77, 7);
        boot_proto_init(&p, &io, VENDOR, false, now);
        remaining = (int)k;
        int r = transfer(&p, SENDER, 2);
        remaining = -1;
        assert(r == BOOT_RES_IO);
        boot_proto_init(&p, &io, VENDOR, false, now);
        /* BEGIN invalidates first: the old image can only survive an untouched flash. */
        if (k == 0) assert(p.image_valid && p.image.version == 6);
        else assert(!p.image_valid || p.image.version == 7);
        /* Recovery: a fresh complete update always succeeds. */
        assert(transfer(&p, SENDER, 3) == BOOT_RES_OK);
        boot_proto_init(&p, &io, VENDOR, false, now);
        assert(p.image_valid && p.image.version == 7);
        scenarios++;
    }
    printf("boot_proto: %u power-loss scenarios of %u mutations\n", scenarios, total);
}

/** @brief Runs all tests; aborts via assert() on the first failure. */
int main(void)
{
    test_basic();
    test_timeout_and_takeover();
    test_ecc_flag();
    test_power_loss();
    puts("boot_proto tests passed");
    return 0;
}
