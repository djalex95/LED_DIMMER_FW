#!/usr/bin/env python3
"""Firmware update of the CAN LED dimmer over NMEA 2000 (proprietary schema 2).

Protocol: docs/CAN_UPDATE_PROTOCOL.md. Image: .ldimg from package_image.py.

Examples (PEAK PCAN-USB on Windows, python-can installed):
  python can_update.py info
  python can_update.py flash build-app-slot/LED_Dimmer.ldimg
  python can_update.py --address 40 abort
  python can_update.py monitor            (continuous status, Ctrl+C ends)
Cerbo/Venus OS (no python-can; raw SocketCAN):
  python3 can_update.py --interface socketcan-raw --channel can0 flash LED_Dimmer.ldimg
"""
import argparse
import random
import socket
import struct
import subprocess
import sys
import time
import zlib

PGN_ISO_REQUEST = 59904
PGN_CLAIM = 60928
PGN_CONTROL = 61184
PGN_DATA = 126720
FAST_PACKET = {PGN_DATA, 126996, 126464, 126208}
SCHEMA = 2
OP_INFO, OP_ENTER, OP_BEGIN, OP_DATA, OP_FINISH, OP_ABORT, OP_BOOT = range(1, 8)
OP_NAMES = {1: "INFO", 2: "ENTER", 3: "BEGIN", 4: "DATA", 5: "FINISH", 6: "ABORT", 7: "BOOT"}
RESULTS = ["OK", "INVALID", "BUSY", "SEQUENCE", "CRC", "IO_ERROR", "NOT_ACTIVE", "NOT_SUPPORTED", "NO_IMAGE"]
MODES = ["APP", "BOOT_WAIT", "BOOT_STANDBY", "BOOT_UPDATE", "BOOT_DONE"]
HEADER_SIZE = 48
BLOCK = 128
PRODUCT = 0x4C440061
APP_BASE = 0x08012000


class UpdateError(Exception):
    """Protocol or transport failure; main() prints it and exits with code 1."""
    pass


def version_text(v):
    """Formats a 0x00MMmmpp version as 'M.m.p' ('-' for none)."""
    return "-" if v in (0, 0xFFFFFFFF) else f"{v >> 16}.{(v >> 8) & 255}.{v & 255}"


# --------------------------------------------------------------------------- transports
class PythonCanTransport:
    """Any python-can interface, e.g. PEAK: interface=pcan channel=PCAN_USBBUS1."""

    def __init__(self, interface, channel, bitrate):
        """Opens the python-can bus (lazy import of python-can)."""
        import can  # imported lazily: not needed for the other transports
        self.can = can
        extra = {"auto_reset": True} if interface == "pcan" else {}  # leave bus-off by itself
        self.bus = can.Bus(interface=interface, channel=channel, bitrate=bitrate, **extra)

    def send(self, can_id, data):
        """Sends one extended CAN frame; waits while the TX queue is full."""
        msg = self.can.Message(arbitration_id=can_id, data=bytes(data), is_extended_id=True)
        for _ in range(200):  # TX queue full: wait instead of dropping a frame
            try:
                self.bus.send(msg, timeout=0.05)
                return
            except self.can.CanError:
                time.sleep(0.005)
        raise UpdateError("CAN adapter does not accept frames (bus off or no other node?)")

    def recv(self, timeout):
        """Returns (can_id, data) of the next extended data frame, or None after timeout."""
        try:
            msg = self.bus.recv(timeout)
        except self.can.CanError as e:  # adapter error state: report as "nothing received"
            raise UpdateError(f"CAN adapter: {e}")
        if msg is None or not msg.is_extended_id or msg.is_remote_frame or msg.is_error_frame:
            return None
        return msg.arbitration_id, bytes(msg.data)

    def close(self):
        """Releases the adapter."""
        self.bus.shutdown()


class RawSocketCanTransport:
    """Linux SocketCAN without python-can (Venus OS on the Cerbo)."""
    FMT = "=IB3x8s"

    def __init__(self, channel):
        self.sock = socket.socket(socket.AF_CAN, socket.SOCK_RAW, socket.CAN_RAW)
        self.sock.bind((channel,))

    def send(self, can_id, data):
        """Sends one extended CAN frame; waits while the TX queue is full."""
        frame = struct.pack(self.FMT, can_id | socket.CAN_EFF_FLAG, len(data), bytes(data).ljust(8, b"\0"))
        for _ in range(200):
            try:
                self.sock.send(frame)
                return
            except OSError:
                time.sleep(0.005)
        raise UpdateError("SocketCAN does not accept frames")

    def recv(self, timeout):
        """Returns (can_id, data) of the next extended data frame, or None after timeout."""
        self.sock.settimeout(max(timeout, 0.0001))
        try:
            frame = self.sock.recv(16)
        except socket.timeout:
            return None
        can_id, dlc, data = struct.unpack(self.FMT, frame)
        if not can_id & socket.CAN_EFF_FLAG or can_id & (socket.CAN_RTR_FLAG | socket.CAN_ERR_FLAG):
            return None
        return can_id & socket.CAN_EFF_MASK, data[:dlc]

    def close(self):
        """Releases the adapter."""
        self.sock.close()


class PipeTransport:
    """Test transport: a simulator process speaking 'id hexdata' lines on stdin/stdout."""

    def __init__(self, command):
        self.proc = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
        import queue
        import threading
        self.queue = queue.Queue()

        def reader():
            for line in self.proc.stdout:
                parts = line.split()
                if len(parts) == 2:
                    self.queue.put((int(parts[0], 16), bytes.fromhex(parts[1])))
        threading.Thread(target=reader, daemon=True).start()

    def send(self, can_id, data):
        """Sends one extended CAN frame; waits while the TX queue is full."""
        self.proc.stdin.write(f"{can_id:08X} {bytes(data).hex()}\n")
        self.proc.stdin.flush()

    def recv(self, timeout):
        """Returns (can_id, data) of the next extended data frame, or None after timeout."""
        import queue
        try:
            return self.queue.get(timeout=max(timeout, 0.0001))
        except queue.Empty:
            return None

    def close(self):
        """Releases the adapter."""
        self.proc.stdin.close()
        self.proc.wait(5)


# --------------------------------------------------------------------------- NMEA 2000 node
def can_id(pgn, priority, src, dst):
    """Builds a 29-bit NMEA 2000 CAN id (PDU1 PGNs carry the destination address)."""
    if (pgn >> 8) & 255 < 240:
        pgn = (pgn & 0x1FF00) | dst
    return (priority & 7) << 26 | pgn << 8 | src


def decode_id(i):
    """Splits a 29-bit CAN id into (pgn, source, destination); destination 255 for PDU2."""
    pgn = (i >> 8) & 0x1FFFF
    dst = 255
    if (pgn >> 8) & 255 < 240:
        dst = pgn & 255
        pgn &= 0x1FF00
    return pgn, i & 255, dst


def name_fields(name):
    """Decodes the fields of a 64-bit NMEA 2000 NAME."""
    return {"unique": name & 0x1FFFFF, "manufacturer": (name >> 21) & 0x7FF, "instance": (name >> 32) & 255,
            "function": (name >> 40) & 255, "class": (name >> 49) & 127, "industry": (name >> 60) & 7}


class Node:
    """Minimal NMEA 2000 participant: own address claim, fast packet, message queue."""

    def __init__(self, transport, manufacturer, address=249, verbose=False):
        """Creates the node with a random unique number; call start() before use."""
        self.t = transport
        self.verbose = verbose
        unique = random.getrandbits(21)
        # Arbitrary address capable PC tool: industry 4, class 25, function 130.
        self.name = unique | manufacturer << 21 | 130 << 40 | 25 << 49 | 4 << 60 | 1 << 63
        self.address = address
        self.sequence = 0
        self.rx = {}
        self.claims = {}  # address -> NAME seen on the bus
        self.pending = []
        self.seen = {}  # source address -> frames received (for monitor)

    def raw_send(self, pgn, dst, data, priority=6):
        """Sends one message; PGNs in FAST_PACKET are split into fast-packet frames."""
        if pgn in FAST_PACKET:
            seq = (self.sequence & 7) << 5
            self.sequence += 1
            frames = [bytes([seq, len(data)]) + data[:6]]
            for idx, pos in enumerate(range(6, len(data), 7), start=1):
                frames.append(bytes([seq | idx]) + data[pos:pos + 7])
            for f in frames:
                self.t.send(can_id(pgn, priority, self.address, dst), f.ljust(8, b"\xff"))
        else:
            self.t.send(can_id(pgn, priority, self.address, dst), data)

    def claim(self):
        """Sends the own address claim (PGN 60928)."""
        self.raw_send(PGN_CLAIM, 255, struct.pack("<Q", self.name))

    def start(self):
        """Claims the address and listens 300 ms for conflicts."""
        self.claim()
        end = time.monotonic() + 0.3
        while time.monotonic() < end:
            self.poll(0.02)
        if self.verbose:
            print(f"Tool address {self.address}")

    def poll(self, timeout):
        """Receive one frame; returns a complete message (pgn, src, dst, data) or None."""
        frame = self.t.recv(timeout)
        if frame is None:
            return None
        i, data = frame
        pgn, src, dst = decode_id(i)
        self.seen[src] = self.seen.get(src, 0) + 1
        if dst not in (255, self.address):
            return None
        if pgn == PGN_CLAIM and len(data) == 8:
            other = struct.unpack("<Q", data)[0]
            self.claims[src] = other
            if src == self.address and other != self.name:
                if other < self.name:  # lower NAME wins: move away
                    self.address = 249 if self.address <= 128 else self.address - 1
                self.claim()
            return (pgn, src, dst, data)
        if pgn == PGN_ISO_REQUEST and len(data) == 3 and int.from_bytes(data, "little") == PGN_CLAIM:
            self.claim()
            return None
        if pgn in FAST_PACKET:
            if not data:
                return None
            key = (pgn, src, data[0] >> 5)
            idx = data[0] & 31
            if idx == 0:
                if len(data) < 2:
                    return None
                self.rx[key] = [data[1], bytearray(data[2:]), 1]
            else:
                s = self.rx.get(key)
                if not s or s[2] != idx:
                    self.rx.pop(key, None)
                    return None
                s[1] += data[1:]
                s[2] += 1
            s = self.rx[key]
            if len(s[1]) >= s[0]:
                del self.rx[key]
                return (pgn, src, dst, bytes(s[1][:s[0]]))
            return None
        return (pgn, src, dst, data)

    def wait(self, predicate, timeout):
        end = time.monotonic() + timeout
        while True:
            left = end - time.monotonic()
            if left <= 0:
                return None
            m = self.poll(min(left, 0.05))
            if m is not None and predicate(m):
                return m


# --------------------------------------------------------------------------- updater
class Updater:
    """Client side of the update protocol (schema 2) for one dimmer."""
    def __init__(self, node, manufacturer, industry=4, verbose=False):
        """Builds the vendor word: manufacturer | 3 << 11 | industry << 13."""
        self.node = node
        self.vendor = manufacturer | 0x1800 | industry << 13
        self.verbose = verbose
        self.address = None
        self.name = None
        self.token = random.randrange(256)
        self.session = 0

    def head(self, op, ident):
        """Common 5-byte request head: vendor, schema, opcode, session id/token."""
        return struct.pack("<HBBB", self.vendor, SCHEMA, op, ident)

    def is_reply(self, m, op, ident, pgn):
        """True if message m is the reply of the target to opcode op with id ident on PGN pgn."""
        p, src, dst, d = m
        return (p == pgn and src == self.address and dst == self.node.address and len(d) >= 8 and
                d[:5] == struct.pack("<HBBB", self.vendor, SCHEMA, op | 0x80, ident))

    def discover(self, address=None, timeout=1.5):
        """Finds exactly one dimmer via ISO request for address claim; raises if none or several."""
        self.node.claims.clear()
        self.node.raw_send(PGN_ISO_REQUEST, 255, PGN_CLAIM.to_bytes(3, "little"))
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            self.node.poll(0.05)
        found = {a: n for a, n in self.node.claims.items()
                 if a != self.node.address and name_fields(n)["manufacturer"] == self.vendor & 0x7FF
                 and name_fields(n)["function"] == 140 and name_fields(n)["class"] == 30}
        if address is not None:
            if address not in found:
                raise UpdateError(f"No dimmer answers at address {address} (found: {sorted(found)})")
            found = {address: found[address]}
        if not found:
            raise UpdateError("No dimmer found on the bus")
        if len(found) > 1:
            raise UpdateError("Several dimmers found, choose one with --address: " +
                              ", ".join(f"{a} (unique {name_fields(n)['unique']})" for a, n in sorted(found.items())))
        self.address, self.name = next(iter(found.items()))
        return self.address

    def wait_reappear(self, timeout):
        """After a reset the device claims again, possibly at another address."""
        # The claim after the reset can be missed (seen with bootloader 1.2.x): ask for claims
        # again every second until the device answers or the timeout ends.
        end = time.monotonic() + timeout
        m = None
        while m is None and time.monotonic() < end:
            m = self.node.wait(lambda m: m[0] == PGN_CLAIM and len(m[3]) == 8 and
                               struct.unpack("<Q", m[3])[0] == self.name, min(1.0, end - time.monotonic()))
            if m is None:
                self.node.raw_send(PGN_ISO_REQUEST, 255, PGN_CLAIM.to_bytes(3, "little"))
        if m is None:
            raise UpdateError("Device did not come back on the bus after reset")
        self.address = m[1]
        self.node.wait(lambda m: False, 0.3)  # let the claim settle (250 ms rule)

    def control(self, op, ident, tail=b"\xff\xff\xff", timeout=1.0, retries=3, pgn_reply=PGN_CONTROL):
        """Sends a control request on PGN 61184 and waits for the reply (with retries); returns the reply data."""
        for attempt in range(retries):
            self.node.raw_send(PGN_CONTROL, self.address, self.head(op, ident) + tail)
            m = self.node.wait(lambda m: self.is_reply(m, op, ident, pgn_reply), timeout)
            if m is not None:
                return m[3]
            if self.verbose:
                print(f"  {OP_NAMES[op]}: no answer, retry {attempt + 1}")
        raise UpdateError(f"No answer to {OP_NAMES[op]}")

    def info(self):
        """Queries mode, versions, image state and session offset (INFO)."""
        self.token = (self.token + 1) & 255
        d = self.control(OP_INFO, self.token, pgn_reply=PGN_DATA)
        if len(d) < 26:
            raise UpdateError("Short INFO reply")
        mode, flags, boot, app, length, nxt, block = struct.unpack_from("<BBIIIIH", d, 6)
        return {"mode": MODES[mode] if mode < len(MODES) else str(mode), "image_valid": bool(flags & 1),
                "hardware": flags >> 2, "ecc_fault": bool(flags & 2), "boot_version": boot, "app_version": app, "app_length": length,
                "next_offset": nxt, "max_block": block}

    @staticmethod
    def result(d):
        """Result name of a reply (byte 5)."""
        r = d[5]
        return RESULTS[r] if r < len(RESULTS) else str(r)

    def enter(self):
        """Asks the running application to reset into the bootloader and waits until the device is back."""
        d = self.control(OP_ENTER, 0, b"UPD")
        if self.result(d) != "OK":
            raise UpdateError(f"ENTER refused: {self.result(d)} (standalone image without bootloader?)")
        self.wait_reappear(10)

    def boot(self):
        """Asks the bootloader to start the installed image and waits until the device is back."""
        d = self.control(OP_BOOT, 0, b"RUN")
        if self.result(d) != "OK":
            raise UpdateError(f"BOOT refused: {self.result(d)}")
        self.wait_reappear(10)

    def abort(self):
        """Aborts the session of this tool (idempotent); returns the result name."""
        return self.result(self.control(OP_ABORT, self.session))

    def flash(self, image, gap_ms=10, progress=print):
        """Installs an .ldimg image: ENTER if needed, BEGIN, DATA blocks, FINISH, BOOT, then checks the running version.

        Lost replies are retried; a SEQUENCE reply resumes at the offset the device reports.
        """
        header, payload = parse_image(image)
        state = self.info()
        check_target(state, header)
        if state["mode"] == "APP":
            progress(f"Application {version_text(state['app_version'])} running, switching to bootloader")
            self.enter()
            state = self.info()
            check_target(state, header)
        if not state["mode"].startswith("BOOT"):
            raise UpdateError(f"Device not in bootloader mode: {state['mode']}")
        session = self.session = random.randrange(1, 256)
        progress(f"Bootloader {version_text(state['boot_version'])}, erasing")
        d = None
        for _ in range(3):
            self.node.raw_send(PGN_DATA, self.address, self.head(OP_BEGIN, session) + b"\xff" + header)
            m = self.node.wait(lambda m: self.is_reply(m, OP_BEGIN, session, PGN_CONTROL), 10.0)
            if m:
                d = m[3]
                break
        if d is None:
            raise UpdateError("No answer to BEGIN")
        if self.result(d) != "OK":
            raise UpdateError(f"BEGIN refused: {self.result(d)}")
        offset, retries, started, shown = 0, 0, time.monotonic(), -1
        while offset < len(payload):
            chunk = payload[offset:offset + BLOCK]
            msg = (self.head(OP_DATA, session) + bytes([len(chunk)]) +
                   struct.pack("<II", offset, zlib.crc32(chunk)) + chunk)
            self.node.raw_send(PGN_DATA, self.address, msg, priority=7)
            m = self.node.wait(lambda m: self.is_reply(m, OP_DATA, session, PGN_CONTROL), 1.0)
            if m is None:
                retries += 1
                if retries > 8:
                    raise UpdateError(f"No answer to DATA at offset {offset}")
                continue
            res, nxt = self.result(m[3]), struct.unpack_from("<H", m[3], 6)[0] * 16
            if res == "OK" or (res == "SEQUENCE" and nxt <= len(payload)):
                offset = min(nxt, len(payload)) if res == "SEQUENCE" else offset + len(chunk)
                retries = 0 if res == "OK" else retries + 1
                if retries > 8:
                    raise UpdateError("Device keeps reporting SEQUENCE")
            elif res == "CRC":
                retries += 1
                if retries > 8:
                    raise UpdateError("Repeated block CRC errors (bus problem?)")
            else:
                raise UpdateError(f"DATA at offset {offset} refused: {res}")
            percent = offset * 100 // len(payload)
            if percent // 10 != shown:
                shown = percent // 10
                progress(f"  {percent:3d} %  {offset}/{len(payload)} bytes")
            if gap_ms:
                time.sleep(gap_ms / 1000)
        d = self.control(OP_FINISH, session, timeout=5.0)
        if self.result(d) != "OK":
            raise UpdateError(f"FINISH failed: {self.result(d)}")
        elapsed = time.monotonic() - started
        progress(f"Image committed ({len(payload)} bytes in {elapsed:.1f} s), starting application")
        self.boot()
        state = self.info()
        check_target(state, header)
        version = struct.unpack_from("<I", header, 16)[0]
        if state["mode"] != "APP":
            raise UpdateError(f"Application did not start, device in {state['mode']}")
        if state["app_version"] != version:
            raise UpdateError(f"Running version {version_text(state['app_version'])} instead of {version_text(version)}")
        progress(f"Done: application {version_text(version)} running at address {self.address}")


def monitor(node, up, address=None, interval=2.0, count=None, out=print):
    """Continuous status for development: queries INFO every interval seconds and never stops on errors.

    Each line shows the time, the dimmer mode and versions, and how many frames the dimmer sent since the
    previous line (heartbeat, claims, ...). count limits the number of queries (tests); None runs until Ctrl+C.
    """
    n = ok = 0
    while count is None or n < count:
        n += 1
        start = time.monotonic()
        stamp = time.strftime("%H:%M:%S")
        try:
            if up.address is None or (address is not None and up.address != address):
                up.discover(address, timeout=1.0)
            s = up.info()
            ok += 1
            frames = node.seen.get(up.address, 0)
            out(f"{stamp} #{n} address {up.address} mode {s['mode']}, application {version_text(s['app_version'])}, "
                f"bootloader {version_text(s['boot_version'])}, {frames} frames from dimmer ({ok}/{n} ok)")
        except UpdateError as e:
            out(f"{stamp} #{n} {e} ({ok}/{n} ok)")
            up.address = None  # discover again next time (device may have reset or changed address)
        node.seen.clear()
        if count is not None and n >= count:
            break
        try:
            node.wait(lambda m: False, max(0.0, interval - (time.monotonic() - start)))  # keep answering requests
        except UpdateError:
            time.sleep(0.2)
    return ok


def check_target(state, header):
    if state["hardware"] != 1:
        raise UpdateError("Expected LED Dimmer Rev 0.6.1, wrong or unknown hardware")
    if state["boot_version"] < struct.unpack_from("<I", header, 20)[0]:
        raise UpdateError("Bootloader missing or too old")


def parse_image(data):
    """Checks an .ldimg file (header fields and CRCs) and returns (header, payload)."""
    if len(data) < HEADER_SIZE + 8:
        raise UpdateError("File too short for an .ldimg image")
    header, payload = data[:HEADER_SIZE], data[HEADER_SIZE:]
    magic, fmt, product, base, version, min_boot, length, crc, hcrc = struct.unpack_from("<4s8I", header)
    if magic != b"LDIM" or fmt != 1 or product != PRODUCT or base != APP_BASE or min_boot < 0x10300:
        raise UpdateError("Not an LED dimmer .ldimg image for the boot slot")
    if hcrc != zlib.crc32(header[:32]) or any(header[36:]):
        raise UpdateError("Image header damaged")
    if length != len(payload) or crc != zlib.crc32(payload):
        raise UpdateError("Image payload length/CRC does not match the header")
    return header, payload


def main(argv=None):
    """Command line entry point; returns the process exit code."""
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--interface", default="pcan", help="python-can interface (pcan), socketcan-raw, or pipe")
    p.add_argument("--channel", default="PCAN_USBBUS1", help="adapter channel, e.g. PCAN_USBBUS1 or can0")
    p.add_argument("--bitrate", type=int, default=250000)
    p.add_argument("--address", type=int, help="device address if several dimmers are on the bus")
    p.add_argument("--manufacturer", type=int, default=2042, help="NMEA manufacturer code of the dimmer")
    p.add_argument("--gap-ms", type=int, default=10, help="pause between blocks to limit bus load")
    p.add_argument("--pipe", help=argparse.SUPPRESS)  # test simulator command line
    p.add_argument("-v", "--verbose", action="store_true")
    sub = p.add_subparsers(dest="command", required=True)
    sub.add_parser("info", help="show bootloader/application versions and mode")
    f = sub.add_parser("flash", help="install an .ldimg image")
    f.add_argument("image")
    sub.add_parser("enter", help="switch a running application into the bootloader")
    sub.add_parser("boot", help="leave the bootloader and start the installed image")
    sub.add_parser("abort", help="abort a running update session of this tool")
    mo = sub.add_parser("monitor", help="continuous status (INFO every --interval s), keeps running on errors")
    mo.add_argument("--interval", type=float, default=2.0, help="seconds between queries (default 2)")
    mo.add_argument("--count", type=int, help="stop after this many queries (default: run until Ctrl+C)")
    a = p.parse_args(argv)

    if a.interface == "pipe":
        import shlex
        transport = PipeTransport(shlex.split(a.pipe))
    elif a.interface == "socketcan-raw":
        transport = RawSocketCanTransport(a.channel)
    else:
        transport = PythonCanTransport(a.interface, a.channel, a.bitrate)
    try:
        node = Node(transport, a.manufacturer, verbose=a.verbose)
        node.start()
        up = Updater(node, a.manufacturer, verbose=a.verbose)
        if a.command == "monitor":
            try:
                ok = monitor(node, up, a.address, a.interval, a.count)
            except KeyboardInterrupt:
                return 0
            return 0 if ok else 1
        up.discover(a.address)
        if a.command == "info":
            s = up.info()
            print(f"Address {up.address}, unique {name_fields(up.name)['unique']}, mode {s['mode']}")
            print(f"Bootloader {version_text(s['boot_version'])}, application {version_text(s['app_version'])} "
                  f"({s['app_length']} bytes), image valid {s['image_valid']}, ECC fault {s['ecc_fault']}")
        elif a.command == "flash":
            with open(a.image, "rb") as fh:
                data = fh.read()
            parse_image(data)
            try:
                up.flash(data, a.gap_ms)
            except KeyboardInterrupt:
                print("Interrupted, sending ABORT. The device stays in the bootloader until a new update.")
                up.abort()
                return 2
        elif a.command == "enter":
            up.enter()
            print(f"Bootloader active at address {up.address}: {up.info()['mode']}")
        elif a.command == "boot":
            up.boot()
            print(f"Device back at address {up.address}: {up.info()['mode']}")
        elif a.command == "abort":
            print(f"ABORT: {up.abort()}")
        return 0
    except UpdateError as e:
        print(f"Error: {e}", file=sys.stderr)
        return 1
    finally:
        transport.close()


if __name__ == "__main__":
    sys.exit(main())
