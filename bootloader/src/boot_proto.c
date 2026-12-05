#include "boot_proto.h"
#include <string.h>

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0; i < 4; i++) {
        p[i] = (uint8_t)(v >> (8 * i));
    }
}

static boot_res map(boot_result r)
{
    switch (r) {
    case BOOT_OK: return BOOT_RES_OK;
    case BOOT_INVALID: return BOOT_RES_INVALID;
    case BOOT_IO_ERROR: return BOOT_RES_IO;
    case BOOT_SEQUENCE: return BOOT_RES_SEQUENCE;
    case BOOT_CRC_ERROR: return BOOT_RES_CRC;
    case BOOT_NOT_ACTIVE: return BOOT_RES_NOT_ACTIVE;
    }
    return BOOT_RES_INVALID;
}

static void end_session(boot_proto *p)
{
    boot_update_abort(&p->update);
    p->active = false;
    p->owner = BOOT_NO_OWNER;
}

void boot_proto_init(boot_proto *p, const boot_io *io, uint16_t vendor, bool ecc_fault, uint32_t now)
{
    memset(p, 0, sizeof *p);
    p->io = *io;
    p->vendor = vendor;
    p->owner = BOOT_NO_OWNER;
    p->ecc_fault = ecc_fault;
    p->idle_since = now;
    boot_update_init(&p->update, io);
    /* After an ECC error the flash must not be read again before it is erased. */
    p->image_valid = !ecc_fault && boot_image_valid(io, &p->image);
}

boot_mode boot_proto_mode(const boot_proto *p)
{
    if (p->active) return BOOT_MODE_UPDATE;
    if (p->done) return BOOT_MODE_DONE;
    return p->image_valid ? BOOT_MODE_STANDBY : BOOT_MODE_WAIT;
}

void boot_proto_poll(boot_proto *p, uint32_t now)
{
    if (p->active && (uint32_t)(now - p->session_since) >= BOOT_SESSION_TIMEOUT_MS) {
        /* The old image was already invalidated by BEGIN: stay in the bootloader. */
        end_session(p);
    }
}

bool boot_proto_should_boot(const boot_proto *p, uint32_t now)
{
    if (!p->image_valid || p->active) return false;
    return p->boot_pending || (uint32_t)(now - p->idle_since) >= BOOT_IDLE_TIMEOUT_MS;
}

/* 8-byte control reply on PGN 61184. Bytes 6..7: next offset in 16-byte units,
 * or mode + 0xFF for ENTER/BOOT. */
static void control_reply(const boot_proto *p, const n2k_message *in, n2k_message *out,
                          uint8_t op, uint8_t id, boot_res r)
{
    memset(out, 0, sizeof *out);
    out->pgn = BOOT_PGN_CONTROL;
    out->dst = in->src;
    out->priority = 6;
    out->len = 8;
    out->data[0] = (uint8_t)p->vendor;
    out->data[1] = (uint8_t)(p->vendor >> 8);
    out->data[2] = BOOT_SCHEMA;
    out->data[3] = (uint8_t)(op | BOOT_REPLY);
    out->data[4] = id;
    out->data[5] = (uint8_t)r;
    if (op == BOOT_OP_ENTER || op == BOOT_OP_BOOT) {
        out->data[6] = (uint8_t)boot_proto_mode(p);
        out->data[7] = 0xFF;
    } else {
        uint32_t units = (p->update.offset + 15u) / 16u;
        out->data[6] = (uint8_t)units;
        out->data[7] = (uint8_t)(units >> 8);
    }
}

static void info_reply(const boot_proto *p, const n2k_message *in, n2k_message *out, uint8_t token)
{
    memset(out, 0, sizeof *out);
    out->pgn = BOOT_PGN_DATA;
    out->dst = in->src;
    out->priority = 6;
    out->len = 26;
    out->data[0] = (uint8_t)p->vendor;
    out->data[1] = (uint8_t)(p->vendor >> 8);
    out->data[2] = BOOT_SCHEMA;
    out->data[3] = BOOT_OP_INFO | BOOT_REPLY;
    out->data[4] = token;
    out->data[5] = (uint8_t)BOOT_RES_OK;
    out->data[6] = (uint8_t)boot_proto_mode(p);
    out->data[7] = (uint8_t)((p->image_valid ? 1u : 0u) | (p->ecc_fault ? 2u : 0u));
    put32(out->data + 8, BOOT_VERSION);
    put32(out->data + 12, p->image_valid ? p->image.version : 0xFFFFFFFFu);
    put32(out->data + 16, p->image_valid ? p->image.length : 0u);
    put32(out->data + 20, p->active ? p->update.offset : 0xFFFFFFFFu);
    out->data[24] = (uint8_t)BOOT_BLOCK_SIZE;
    out->data[25] = (uint8_t)(BOOT_BLOCK_SIZE >> 8);
}

static boot_res begin(boot_proto *p, const n2k_message *in)
{
    uint8_t id = in->data[4];
    const uint8_t *header = in->data + 6;
    if (id == 0 || in->data[5] != 0xFF) return BOOT_RES_INVALID;
    if (p->active && p->owner != in->src) return BOOT_RES_BUSY;
    /* Lost ACK: an identical BEGIN before any data is acknowledged without erasing again. */
    if (p->active && p->session == id && p->update.offset == 0 &&
        memcmp(p->update.header, header, BOOT_HEADER_SIZE) == 0) {
        return BOOT_RES_OK;
    }
    boot_manifest m;
    if (!boot_manifest_decode(header, &m)) return BOOT_RES_INVALID;
    /* From here on flash is modified: the old image is gone, whatever happens next. */
    end_session(p);
    p->image_valid = false;
    p->done = false;
    boot_result r = boot_update_begin(&p->update, header);
    if (r != BOOT_OK) return map(r);
    p->ecc_fault = false; /* affected pages were erased */
    p->active = true;
    p->owner = in->src;
    p->session = id;
    return BOOT_RES_OK;
}

static boot_res owned(const boot_proto *p, const n2k_message *in)
{
    if (!p->active) return BOOT_RES_NOT_ACTIVE;
    if (p->owner != in->src) return BOOT_RES_BUSY;
    if (p->session != in->data[4]) return BOOT_RES_NOT_ACTIVE;
    return BOOT_RES_OK;
}

static boot_res data(boot_proto *p, const n2k_message *in)
{
    uint8_t n = in->data[5];
    if (n == 0 || n > BOOT_BLOCK_SIZE || in->len != 14u + n) return BOOT_RES_INVALID;
    boot_res r = owned(p, in);
    if (r != BOOT_RES_OK) return r;
    r = map(boot_update_write(&p->update, get32(in->data + 6), in->data + 14, n, get32(in->data + 10)));
    if (!p->update.active) end_session(p);
    return r;
}

static boot_res finish(boot_proto *p, const n2k_message *in)
{
    /* Lost ACK after commit: repeat the positive answer to the same sender/session. */
    if (!p->active && p->done && p->owner == in->src && p->session == in->data[4]) return BOOT_RES_OK;
    boot_res r = owned(p, in);
    if (r != BOOT_RES_OK) return r;
    r = map(boot_update_finish(&p->update));
    if (r == BOOT_RES_OK) {
        p->active = false; /* owner/session kept for the duplicate check above */
        p->done = true;
        p->image_valid = boot_image_valid(&p->io, &p->image);
        if (!p->image_valid) {
            p->done = false;
            r = BOOT_RES_IO;
        }
    } else if (!p->update.active) {
        end_session(p);
    }
    return r;
}

bool boot_proto_handle(boot_proto *p, const n2k_message *in, n2k_message *out, uint32_t now)
{
    boot_proto_poll(p, now);
    if (in->src > N2K_MAX_ADDRESS || in->len < 8) return false;
    bool control = in->pgn == BOOT_PGN_CONTROL;
    if ((!control && in->pgn != BOOT_PGN_DATA) || (control && in->len != 8)) return false;
    if (in->data[0] != (uint8_t)p->vendor || in->data[1] != (uint8_t)(p->vendor >> 8) ||
        in->data[2] != BOOT_SCHEMA || (in->data[3] & BOOT_REPLY)) {
        return false;
    }
    uint8_t op = in->data[3], id = in->data[4];
    p->idle_since = now;
    if (p->active && p->owner == in->src) p->session_since = now;
    boot_res r;
    switch (op) {
    case BOOT_OP_INFO:
        if (!control) return false;
        info_reply(p, in, out, id);
        return true;
    case BOOT_OP_ENTER:
        if (!control) return false;
        r = memcmp(in->data + 5, "UPD", 3) == 0 ? BOOT_RES_OK : BOOT_RES_INVALID;
        break;
    case BOOT_OP_BEGIN:
        if (control || in->len != 6u + BOOT_HEADER_SIZE) return false;
        r = begin(p, in);
        if (r == BOOT_RES_OK) p->session_since = now;
        break;
    case BOOT_OP_DATA:
        if (control) return false;
        r = data(p, in);
        break;
    case BOOT_OP_FINISH:
        if (!control) return false;
        r = finish(p, in);
        break;
    case BOOT_OP_ABORT:
        if (!control) return false;
        r = owned(p, in);
        if (r == BOOT_RES_OK) {
            end_session(p);
        } else if (r == BOOT_RES_NOT_ACTIVE) {
            r = BOOT_RES_OK; /* nothing running: abort is idempotent */
        }
        break;
    case BOOT_OP_BOOT:
        if (!control) return false;
        if (memcmp(in->data + 5, "RUN", 3) != 0) {
            r = BOOT_RES_INVALID;
        } else if (p->active) {
            r = BOOT_RES_BUSY;
        } else if (!p->image_valid) {
            r = BOOT_RES_NO_IMAGE;
        } else {
            p->boot_pending = true;
            r = BOOT_RES_OK;
        }
        break;
    default:
        r = BOOT_RES_NOT_SUPPORTED;
        break;
    }
    control_reply(p, in, out, op, id, r);
    return true;
}
