/**
 * @file boot_proto.c
 * @brief CAN update protocol (schema 2): request filter, session handling and replies.
 *
 * Message layout of every request and reply (PGN 61184 single frame, PGN 126720 fast packet):
 * - bytes 0..1: vendor word (little endian), must match boot_proto::vendor
 * - byte 2:     schema (BOOT_SCHEMA)
 * - byte 3:     opcode, BOOT_REPLY bit set in replies
 * - byte 4:     session id (BEGIN/DATA/FINISH/ABORT) or token (INFO/ENTER/BOOT)
 * - byte 5..:   opcode specific
 *
 * Full description: docs/CAN_UPDATE_PROTOCOL.md.
 */
#include "boot_proto.h"
#include <string.h>

/** @brief Reads a little-endian 32-bit value. */
static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/** @brief Writes a little-endian 32-bit value. */
static void put32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0; i < 4; i++) {
        p[i] = (uint8_t)(v >> (8 * i));
    }
}

/** @brief Maps a flash/update result (boot_image.h) to a protocol result code. */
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

/**
 * @brief Ends the running session (if any) and releases the owner.
 *
 * Already written flash is left as it is; the image stays invalid until a
 * new session commits.
 */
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

/** @brief Current mode as reported in INFO and ENTER/BOOT replies. */
boot_mode boot_proto_mode(const boot_proto *p)
{
    if (p->active) return BOOT_MODE_UPDATE;
    if (p->done) return BOOT_MODE_DONE;
    return p->image_valid ? BOOT_MODE_STANDBY : BOOT_MODE_WAIT;
}

/** @brief Ends a session whose owner was silent for BOOT_SESSION_TIMEOUT_MS. */
void boot_proto_poll(boot_proto *p, uint32_t now)
{
    /* Signed difference: a request handled with a newer tick than @p now (the caller's
     * loop time) must not look like a session that is 49 days old. */
    if (p->active && (int32_t)(now - p->session_since) >= (int32_t)BOOT_SESSION_TIMEOUT_MS) {
        /* The old image was already invalidated by BEGIN: stay in the bootloader. */
        end_session(p);
    }
}

/** @brief True after an accepted BOOT or after BOOT_IDLE_TIMEOUT_MS of silence, if a valid image exists and no session runs. */
bool boot_proto_should_boot(const boot_proto *p, uint32_t now)
{
    if (!p->image_valid || p->active) return false;
    return p->boot_pending || (int32_t)(now - p->idle_since) >= (int32_t)BOOT_IDLE_TIMEOUT_MS;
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

/**
 * @brief Builds the 26-byte INFO reply (PGN 126720).
 *
 * Bytes 6: mode, 7: flags (bit0 image valid, bit1 ECC fault), 8..11: bootloader
 * version, 12..15: image version (0xFFFFFFFF if none), 16..19: image length,
 * 20..23: write offset of the running session (0xFFFFFFFF if none),
 * 24..25: maximum DATA block size.
 */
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
    out->data[7] = (uint8_t)(BOOT_HW_FLAGS | (p->image_valid ? 1u : 0u) | (p->ecc_fault ? 2u : 0u));
    put32(out->data + 8, BOOT_VERSION);
    put32(out->data + 12, p->image_valid ? p->image.version : 0xFFFFFFFFu);
    put32(out->data + 16, p->image_valid ? p->image.length : 0u);
    put32(out->data + 20, p->active ? p->update.offset : 0xFFFFFFFFu);
    out->data[24] = (uint8_t)BOOT_BLOCK_SIZE;
    out->data[25] = (uint8_t)(BOOT_BLOCK_SIZE >> 8);
}

/**
 * @brief BEGIN: validates the manifest header and starts a session.
 *
 * Byte 5 must be 0xFF, bytes 6.. carry the BOOT_HEADER_SIZE manifest header.
 * A running session of another sender is refused with BUSY. Starting the
 * session invalidates and erases the old image.
 */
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

/** @brief Checks that a session runs and belongs to the sender and session id of @p in. */
static boot_res owned(const boot_proto *p, const n2k_message *in)
{
    if (!p->active) return BOOT_RES_NOT_ACTIVE;
    if (p->owner != in->src) return BOOT_RES_BUSY;
    if (p->session != in->data[4]) return BOOT_RES_NOT_ACTIVE;
    return BOOT_RES_OK;
}

/**
 * @brief DATA: writes one block of the image.
 *
 * Byte 5: block length n (1..BOOT_BLOCK_SIZE), bytes 6..9: image offset,
 * 10..13: CRC32 of the block, 14..: n data bytes. A fatal write error ends
 * the session.
 */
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

/**
 * @brief FINISH: checks the complete image, writes the commit record and re-reads the image.
 *
 * A repeated FINISH of the same sender/session after a successful commit is
 * answered with OK again (lost acknowledgement).
 */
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

/**
 * @brief Filters one received message and dispatches it to the opcode handler.
 *
 * Messages with a wrong PGN, length, vendor or schema and replies of other
 * nodes are ignored (return false). Every accepted request restarts the idle
 * timer; requests of the session owner also restart the session timer.
 */
bool boot_proto_handle(boot_proto *p, const n2k_message *in, n2k_message *out, uint32_t now)
{
    boot_proto_poll(p, now);
    if ((in->src > N2K_MAX_ADDRESS && in->src != BOOT_BLE_SOURCE) || in->len < 8) return false;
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
