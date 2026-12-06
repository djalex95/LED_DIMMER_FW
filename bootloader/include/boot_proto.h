/**
 * @file boot_proto.h
 * @brief CAN update protocol (schema 2) of the bootloader.
 */
#ifndef BOOT_PROTO_H
#define BOOT_PROTO_H
/* Transport-independent state machine of the CAN update protocol (schema 2).
 * Pure C: no HAL, no timers of its own. The caller feeds received messages that
 * are addressed to the node's current address and sends the returned reply. */
#include "boot_image.h"
#include "boot_shared.h"
#include "n2k.h"

/** @brief boot_proto::owner value when no session exists. */
#define BOOT_NO_OWNER 0xFFu

/** @brief Protocol state. */
typedef struct {
    boot_update update;
    boot_io io;
    uint16_t vendor;        /* manufacturer | 3<<11 | industry<<13 */
    uint8_t owner;          /* source address owning the session, BOOT_NO_OWNER if none */
    uint8_t session;        /* sender-chosen session id 1..255 */
    bool active;            /* session running: flash is being written */
    bool done;              /* last session committed a valid image */
    bool image_valid;       /* a complete, committed image is in flash */
    bool ecc_fault;         /* started after a flash ECC error: image never trusted */
    bool boot_pending;      /* BOOT accepted: caller resets after the reply is sent */
    boot_manifest image;    /* valid only if image_valid */
    uint32_t idle_since;    /* last schema-2 request from anyone */
    uint32_t session_since; /* last request of the session owner */
} boot_proto;

/**
 * @brief Initialises the protocol and checks the current image.
 * @param p         Instance.
 * @param io        Flash access (full access needed for updates).
 * @param vendor    Vendor word expected in bytes 0..1 of every request.
 * @param ecc_fault Started after a flash ECC error: image is treated as invalid.
 * @param now_ms    Current time in ms.
 */
void boot_proto_init(boot_proto *, const boot_io *, uint16_t vendor, bool ecc_fault, uint32_t now_ms);
/* Returns true if *reply must be sent (pgn, dst, len and data are filled). */
/**
 * @brief Handles one received message (61184 or 126720, addressed to this node).
 * @param p      Instance.
 * @param in     Received message.
 * @param reply  Receives the reply.
 * @param now_ms Current time in ms.
 * @return true if @p reply must be sent.
 */
bool boot_proto_handle(boot_proto *, const n2k_message *in, n2k_message *reply, uint32_t now_ms);
/* Expire a stalled session. Call periodically. */
/** @brief Expires a session after BOOT_SESSION_TIMEOUT_MS without owner request. Call periodically. */
void boot_proto_poll(boot_proto *, uint32_t now_ms);
/* True when the caller should leave the bootloader (via reset) to start the image. */
/**
 * @brief Tells whether the caller should reset to start the application.
 *
 * True after an accepted BOOT, or after BOOT_IDLE_TIMEOUT_MS without schema-2
 * request while a valid image exists and no session runs.
 */
bool boot_proto_should_boot(const boot_proto *, uint32_t now_ms);
/** @brief Current mode for INFO and LEDs. */
boot_mode boot_proto_mode(const boot_proto *);

#endif
