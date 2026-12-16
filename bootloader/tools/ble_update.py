#!/usr/bin/env python3
"""Firmware update of the LED dimmer over Bluetooth LE (Proteus-IV, app protocol op 0x30).

The CAN update messages (schema 2, docs/CAN_UPDATE_PROTOCOL.md) travel unchanged in
op 0x30 of the BLE app protocol (docs/BLE_APP_PROTOCOL.md). Image: .ldimg as for CAN.

Needs Python 3.9+ and bleak (pip install bleak); Windows 10/11, Linux or macOS.

Examples:
  python ble_update.py scan
  python ble_update.py info                       (the only dimmer in range)
  python ble_update.py --name LED-Dimmer-6497EE9F flash LED_Dimmer.ldimg
  python ble_update.py --address D8:47:8F:12:34:56 abort
  python ble_update.py --pin 654321 info          (dimmer with a changed BLE PIN)

Pairing: the module only accepts the notify subscription on a bonded link. When the
dimmer is not paired yet, the script pairs with the PIN (--pin, default 123456; on
Windows through WinRT with PIN entry, elsewhere through bleak). --no-pair disables this.
"""
import argparse
import asyncio
import pathlib
import random
import struct
import subprocess
import re
import sys
import time
import warnings
import zlib

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from can_update import (check_target, BLOCK, MODES, OP_ABORT, OP_BEGIN, OP_BOOT, OP_DATA, OP_ENTER, OP_FINISH,  # noqa: E402
                        OP_INFO, OP_NAMES, RESULTS, SCHEMA, UpdateError, parse_image, version_text)

SERVICE_UUID = "b70c0001-686c-4036-bb28-b797ae6a8d3a"
RX_UUID = "b70c0002-686c-4036-bb28-b797ae6a8d3a"   # app -> dimmer, write without response
TX_UUID = "b70c0003-686c-4036-bb28-b797ae6a8d3a"   # dimmer -> app, notify
NAME_PREFIX = "LED-Dimmer-"
OP_GET_INFO, OP_UPDATE = 0x01, 0x30
STATUS = {0: "OK", 1: "INVALID", 2: "LOCKED", 3: "NOT_READY", 4: "IO_ERROR", 5: "UNKNOWN_OP", 6: "BAD_LENGTH",
          7: "BUSY", 8: "NOT_SUPPORTED", 9: "AUTH_REQUIRED", 10: "STORAGE_ERROR", 11: "DISABLED", 12: "TOO_LONG"}
CAP_UPDATE, CAP_BOOTLOADER = 1 << 3, 1 << 5
MIN_PAYLOAD = 3 + 14 + BLOCK  # DATA request: op, seq, 14-byte head, 128-byte block
DEFAULT_PIN = "123456"         # factory PIN of the dimmer (static passkey of the module)


async def windows_is_paired(address):
    """True when Windows holds a pairing for this address (WinRT)."""
    from winrt.windows.devices.bluetooth import BluetoothLEDevice
    dev = await BluetoothLEDevice.from_bluetooth_address_async(int(address.replace(":", ""), 16))
    if dev is None:
        return False
    try:
        return dev.device_information.pairing.is_paired
    finally:
        dev.close()


async def windows_pair(address, pin, verbose=False, renew=False):
    """Pairs with the dimmer through WinRT with PIN entry (bleak's pair() only knows Just Works).

    renew: delete an existing Windows pairing first (the dimmer lost its bond, e.g. factory reset).

    Returns the result text; raises UpdateError when pairing fails.
    """
    from winrt.windows.devices.bluetooth import BluetoothLEDevice
    from winrt.windows.devices.enumeration import (DeviceInformation, DevicePairingKinds,
                                                   DevicePairingProtectionLevel, DevicePairingResultStatus)
    dev = await BluetoothLEDevice.from_bluetooth_address_async(int(address.replace(":", ""), 16))
    if dev is None:
        raise UpdateError(f"Pairing: device {address} not known to Windows")
    try:
        pairing = dev.device_information.pairing
        if pairing.is_paired and renew:
            r = await pairing.unpair_async()
            if verbose:
                print(f"  old Windows pairing removed ({r.status.name})")
            # The pairing object is a snapshot (still says paired, not pairable): read it again.
            for _ in range(10):
                await asyncio.sleep(0.5)
                pairing = (await DeviceInformation.create_from_id_async(dev.device_information.id)).pairing
                if not pairing.is_paired and pairing.can_pair:
                    break
        elif pairing.is_paired:
            return "already paired"
        if not pairing.can_pair and not renew:
            raise UpdateError("Pairing: Windows reports the device as not pairable")
        custom = pairing.custom
        asked = []

        def handler(_sender, args):
            kind = args.pairing_kind
            asked.append(kind)
            if kind == DevicePairingKinds.PROVIDE_PIN:
                args.accept(pin)
            else:  # CONFIRM_ONLY, CONFIRM_PIN_MATCH
                args.accept()

        token = custom.add_pairing_requested(handler)
        try:
            kinds = (DevicePairingKinds.PROVIDE_PIN | DevicePairingKinds.CONFIRM_ONLY |
                     DevicePairingKinds.CONFIRM_PIN_MATCH)
            with warnings.catch_warnings():  # pywinrt marks this overload deprecated; it still is the one
                warnings.simplefilter("ignore", DeprecationWarning)  # that takes the protection level
                result = await custom.pair_with_protection_level_async(
                    kinds, DevicePairingProtectionLevel.ENCRYPTION_AND_AUTHENTICATION)
        finally:
            custom.remove_pairing_requested(token)
        if verbose:
            names = {DevicePairingKinds.PROVIDE_PIN: f"PIN {pin} entered", DevicePairingKinds.CONFIRM_ONLY:
                     "confirm only", DevicePairingKinds.CONFIRM_PIN_MATCH: "PIN match confirmed"}
            print(f"  pairing requested: {', '.join(names.get(k, str(int(k))) for k in asked) or '-'}, "
                  f"result {result.status.name}")
        if result.status not in (DevicePairingResultStatus.PAIRED, DevicePairingResultStatus.ALREADY_PAIRED):
            hint = " (wrong PIN?)" if result.status == DevicePairingResultStatus.AUTHENTICATION_FAILURE else ""
            raise UpdateError(f"Pairing failed: {result.status.name}{hint}")
        return result.status.name
    finally:
        dev.close()


class BleTransport:
    """One BLE link to the dimmer via bleak; synchronous wrapper around its own event loop."""

    def __init__(self, name=None, address=None, timeout=10.0, verbose=False, pin=DEFAULT_PIN, pair=True):
        import bleak  # imported here so the pipe test runs without bleak
        self.bleak = bleak
        self.name, self.address, self.timeout, self.verbose = name, address, timeout, verbose
        self.pin, self.pair = pin, pair
        self.loop = asyncio.new_event_loop()
        self.client = None
        self.queue = None

    def run(self, coro):
        return self.loop.run_until_complete(coro)

    async def _find(self, timeout):
        """Finds the dimmer: by address, by exact name, or the only device named LED-Dimmer-*."""
        if self.address:
            return await self.bleak.BleakScanner.find_device_by_address(self.address, timeout=timeout)
        found = {}

        def seen(dev, adv):
            name = adv.local_name or dev.name or ""
            if (self.name and name == self.name) or (not self.name and (name.startswith(NAME_PREFIX) or
                                                                         SERVICE_UUID in adv.service_uuids)):
                found[dev.address] = (dev, name)
        async with self.bleak.BleakScanner(detection_callback=seen):
            end = time.monotonic() + timeout
            while time.monotonic() < end and not (self.name and found):
                await asyncio.sleep(0.2)
        if len(found) > 1:
            raise UpdateError("Several dimmers in range, choose one with --name or --address: " +
                              ", ".join(f"{n} ({a})" for a, (d, n) in sorted(found.items())))
        return next(iter(found.values()))[0] if found else None

    async def _connect(self, timeout):
        if self.address and sys.platform == "win32" and await windows_is_paired(self.address):
            # Paired dimmer with a known address: connect directly. Windows reconnects a paired
            # device on its own after a reset, the module then stops advertising and a scan finds
            # nothing (seen after the update restart).
            from bleak.backends.device import BLEDevice
            dev = BLEDevice(self.address, self.name, None)
        else:
            dev = await self._find(timeout)
        if dev is None:
            raise UpdateError("Dimmer not found (in range, switched on, not connected to another app?)")
        self.address = dev.address
        if self.pair and sys.platform == "win32":
            # Pair before connecting: Windows otherwise answers the module's PIN request itself
            # (Just Works only) and the link is gone before its own PIN dialog shows up.
            result = await windows_pair(dev.address, self.pin, self.verbose)
            if self.verbose and result != "already paired":
                print(f"Paired with {dev.address} ({result})")
        self.client = self.bleak.BleakClient(dev)
        await self.client.connect(timeout=timeout)
        self.queue = asyncio.Queue()
        try:
            await self.client.start_notify(TX_UUID, lambda _c, data: self.queue.put_nowait(bytes(data)))
        except Exception as e:  # noqa: BLE001
            # The Proteus module only accepts the notify subscription on a bonded (encrypted) link.
            # Insufficient Authentication/Encryption: not bonded. Unreachable: Windows still has a
            # bond the dimmer no longer knows (factory reset, 'ble unbond'), the module drops the link.
            if not any(t in str(e) for t in ("uthentication", "ncryption", "Unreachable")):
                raise
            if not self.pair:
                raise UpdateError("Notify needs pairing, but --no-pair is set") from e
            if sys.platform == "win32":
                print("Notify refused (stale or missing pairing), removing the Windows pairing and pairing again ...")
                # Paired before, but one side lost the bond: drop the Windows pairing and pair again.
                await self.client.disconnect()
                # wait until the module advertises again, so that Windows can pair with it
                await self.bleak.BleakScanner.find_device_by_address(self.address, timeout=5.0)
                try:
                    await windows_pair(self.address, self.pin, self.verbose, renew=True)
                except UpdateError as pe:
                    raise UpdateError(f"{pe}. PIN changed? Use --pin <new PIN>") from pe
                await self.client.connect(timeout=timeout)
            else:
                if self.verbose:
                    print("Notify needs pairing, pairing with the module ...")
                try:
                    await self.client.pair()
                except Exception as pe:  # noqa: BLE001
                    raise UpdateError(f"Pairing failed ({pe})") from pe
            try:
                await self.client.start_notify(TX_UUID, lambda _c, data: self.queue.put_nowait(bytes(data)))
            except Exception as e2:  # noqa: BLE001
                raise UpdateError(f"Notify still refused after pairing again ({e2}). PIN changed? "
                                  "Use --pin <new PIN>") from e2
        await asyncio.sleep(0.3)  # the module opens the data channel after the CCCD write

    def connect(self, timeout=None):
        self.run(self._connect(timeout or self.timeout))
        return self.address

    def payload(self):
        """Usable bytes per message (ATT MTU - 3)."""
        return (getattr(self.client, "mtu_size", 23) or 23) - 3

    async def _request(self, msg, timeout):
        while not self.queue.empty():
            self.queue.get_nowait()
        await self.client.write_gatt_char(RX_UUID, msg, response=False)
        end = self.loop.time() + timeout
        while True:
            rest = end - self.loop.time()
            if rest <= 0:
                return None
            try:
                data = await asyncio.wait_for(self.queue.get(), rest)
            except asyncio.TimeoutError:
                return None
            if len(data) >= 3 and data[0] == (msg[0] | 0x80) and data[1] == msg[1]:
                return data  # events (0x41, 0x42) and late responses are skipped

    def request(self, msg, timeout):
        return self.run(self._request(msg, timeout))

    async def _disconnect(self):
        if self.client is not None:
            try:
                await self.client.disconnect()
            except Exception:  # noqa: BLE001 - link may already be gone after a reset
                pass
            self.client = None

    def reconnect(self, timeout):
        """After a reset of the dimmer: drop the old link and find the device again (same address)."""
        self.run(self._disconnect())
        end = time.monotonic() + timeout
        while True:
            try:
                return self.connect(min(10.0, max(1.0, end - time.monotonic())))
            except Exception as e:  # noqa: BLE001
                if time.monotonic() >= end:
                    raise UpdateError(f"Device did not come back after the reset: {e}")
                time.sleep(0.5)

    def close(self):
        self.run(self._disconnect())
        self.loop.close()


class PipeTransport:
    """Test transport: one hex line per message to/from a simulator (bootloader/tests/sim_device --ble)."""

    def __init__(self, command):
        self.p = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
        self.address = "pipe"

    def connect(self, timeout=None):
        return self.address

    def payload(self):
        return 244

    def request(self, msg, timeout):
        self.p.stdin.write(msg.hex() + "\n")
        self.p.stdin.flush()
        line = self.p.stdout.readline().strip()
        return bytes.fromhex(line) if line and line != "-" else None

    def reconnect(self, timeout):
        return self.address

    def close(self):
        self.p.stdin.close()
        self.p.wait(5)


class BleUpdater:
    """Client side of the update protocol (schema 2) over the BLE app protocol."""

    def __init__(self, transport, manufacturer=2042, industry=4, verbose=False):
        self.t = transport
        self.vendor = manufacturer | 0x1800 | industry << 13
        self.verbose = verbose
        self.seq = random.randrange(256)
        self.token = random.randrange(256)
        self.session = 0

    def call(self, op, args=b"", timeout=1.0, retries=3):
        """Sends one app protocol request; returns (status name, data). Lost messages are retried."""
        for attempt in range(retries):
            self.seq = (self.seq + 1) & 255
            r = self.t.request(bytes([op, self.seq]) + args, timeout)
            if r is not None:
                return STATUS.get(r[2], str(r[2])), r[3:]
            if self.verbose:
                print(f"  op 0x{op:02X}: no answer, retry {attempt + 1}")
        raise UpdateError(f"No answer to op 0x{op:02X}")

    def head(self, op, ident):
        return struct.pack("<HBBB", self.vendor, SCHEMA, op, ident)

    def schema2(self, op, ident, tail=b"\xff\xff\xff", timeout=1.0, retries=3):
        """Sends one schema 2 request through op 0x30; returns the schema 2 reply bytes."""
        status, d = self.call(OP_UPDATE, self.head(op, ident) + tail, timeout, retries)
        if status != "OK":
            raise UpdateError(f"{OP_NAMES[op]}: BLE status {status}")
        if len(d) < 8 or d[:5] != struct.pack("<HBBB", self.vendor, SCHEMA, op | 0x80, ident):
            raise UpdateError(f"{OP_NAMES[op]}: unexpected reply {d.hex()}")
        return d

    @staticmethod
    def result(d):
        return RESULTS[d[5]] if d[5] < len(RESULTS) else str(d[5])

    def device_info(self):
        """GET_INFO (0x01): versions, serial number, capabilities."""
        status, d = self.call(OP_GET_INFO)
        if status != "OK" or len(d) < 16:
            raise UpdateError(f"GET_INFO failed: {status}")
        proto, app, boot, serial, channels, caps = struct.unpack_from("<BIIIBH", d)
        return {"protocol": proto, "app_version": app, "boot_version": boot, "serial": serial,
                "channels": channels, "capabilities": caps, "bootloader": bool(caps & CAP_BOOTLOADER)}

    def info(self):
        self.token = (self.token + 1) & 255
        d = self.schema2(OP_INFO, self.token)
        if len(d) < 26:
            raise UpdateError("Short INFO reply")
        mode, flags, boot, app, length, nxt, block = struct.unpack_from("<BBIIIIH", d, 6)
        return {"mode": MODES[mode] if mode < len(MODES) else str(mode), "image_valid": bool(flags & 1),
                "hardware": flags >> 2, "ecc_fault": bool(flags & 2), "boot_version": boot, "app_version": app, "app_length": length,
                "next_offset": nxt, "max_block": block}

    def _reset_command(self, op, tail):
        """ENTER/BOOT: the dimmer resets right after its reply, so a lost reply is not an error;
        the caller checks the mode after reconnecting."""
        try:
            d = self.schema2(op, 0, tail, timeout=2.0, retries=1)
            if self.result(d) != "OK":
                raise UpdateError(f"{OP_NAMES[op]} refused: {self.result(d)}")
        except UpdateError as e:
            if "No answer" not in str(e):
                raise
            if self.verbose:
                print(f"  {OP_NAMES[op]}: reply lost (device resets), reconnecting")
        time.sleep(1.0)  # the dimmer resets, the module restarts
        self.t.reconnect(30)

    def enter(self):
        self._reset_command(OP_ENTER, b"UPD")

    def boot(self):
        self._reset_command(OP_BOOT, b"RUN")

    def abort(self):
        return self.result(self.schema2(OP_ABORT, self.session))

    def flash(self, image, progress=print):
        """ENTER if needed, BEGIN, DATA blocks, FINISH, BOOT, then checks the running version."""
        header, payload = parse_image(image)
        if self.t.payload() < MIN_PAYLOAD:
            raise UpdateError(f"BLE payload {self.t.payload()} bytes, needs {MIN_PAYLOAD} (MTU >= {MIN_PAYLOAD + 3})")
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
        d = self.schema2(OP_BEGIN, session, b"\xff" + header, timeout=10.0)
        if self.result(d) != "OK":
            raise UpdateError(f"BEGIN refused: {self.result(d)}")
        offset, retries, started, shown = 0, 0, time.monotonic(), -1
        while offset < len(payload):
            chunk = payload[offset:offset + BLOCK]
            tail = bytes([len(chunk)]) + struct.pack("<II", offset, zlib.crc32(chunk)) + chunk
            try:
                d = self.schema2(OP_DATA, session, tail, retries=1)
            except UpdateError:
                retries += 1
                if retries > 8:
                    raise
                continue
            res, nxt = self.result(d), struct.unpack_from("<H", d, 6)[0] * 16
            if res == "OK" or (res == "SEQUENCE" and nxt <= len(payload)):
                offset = min(nxt, len(payload)) if res == "SEQUENCE" else offset + len(chunk)
                retries = 0 if res == "OK" else retries + 1
                if retries > 8:
                    raise UpdateError("Device keeps reporting SEQUENCE")
            elif res == "CRC":
                retries += 1
                if retries > 8:
                    raise UpdateError("Repeated block CRC errors")
            else:
                raise UpdateError(f"DATA at offset {offset} refused: {res}")
            percent = offset * 100 // len(payload)
            if percent // 10 != shown:
                shown = percent // 10
                progress(f"  {percent:3d} %  {offset}/{len(payload)} bytes")
        d = self.schema2(OP_FINISH, session, timeout=5.0)
        if self.result(d) != "OK":
            raise UpdateError(f"FINISH failed: {self.result(d)}")
        progress(f"Image committed ({len(payload)} bytes in {time.monotonic() - started:.1f} s), starting application")
        self.boot()
        state = self.info()
        check_target(state, header)
        version = struct.unpack_from("<I", header, 16)[0]
        if state["mode"] != "APP":
            raise UpdateError(f"Application did not start, device in {state['mode']}")
        if state["app_version"] != version:
            raise UpdateError(f"Running version {version_text(state['app_version'])} instead of {version_text(version)}")
        progress(f"Done: application {version_text(version)} running")


def scan(timeout=5.0):
    """Lists LED dimmers in range (name, address, RSSI)."""
    import bleak

    async def run():
        devs = await bleak.BleakScanner.discover(timeout=timeout, return_adv=True)
        return [(adv.local_name or d.name or "", d.address, adv.rssi) for d, adv in devs.values()
                if (adv.local_name or d.name or "").startswith(NAME_PREFIX) or SERVICE_UUID in adv.service_uuids]
    return asyncio.run(run())


def main(argv=None):
    """Command line entry point; returns the process exit code."""
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--name", help="advertised name, e.g. LED-Dimmer-6497EE9F (default: the only dimmer in range)")
    p.add_argument("--address", help="BLE address of the dimmer")
    p.add_argument("--manufacturer", type=int, default=2042, help="NMEA manufacturer code of the dimmer")
    p.add_argument("--pipe", help=argparse.SUPPRESS)  # test simulator command line
    p.add_argument("--pin", default=DEFAULT_PIN,
                   help=f"BLE PIN of the dimmer for pairing, 6 digits (default {DEFAULT_PIN})")
    p.add_argument("--no-pair", action="store_true", help="never pair, fail if the link needs pairing")
    p.add_argument("-v", "--verbose", action="store_true")
    sub = p.add_subparsers(dest="command", required=True)
    sub.add_parser("scan", help="list dimmers in range")
    sub.add_parser("info", help="show versions, serial number and mode")
    f = sub.add_parser("flash", help="install an .ldimg image")
    f.add_argument("image")
    sub.add_parser("enter", help="switch a running application into the bootloader")
    sub.add_parser("boot", help="leave the bootloader and start the installed image")
    sub.add_parser("abort", help="abort a running update session")
    a = p.parse_args(argv)
    if not re.fullmatch(r"\d{6}", a.pin):
        p.error("--pin needs exactly 6 digits")

    if a.command == "scan":
        found = scan()
        for name, address, rssi in sorted(found):
            print(f"{name}  {address}  RSSI {rssi} dBm")
        if not found:
            print("No dimmer found")
        return 0 if found else 1
    if a.pipe:
        import shlex
        transport = PipeTransport(shlex.split(a.pipe))
    else:
        transport = BleTransport(a.name, a.address, verbose=a.verbose, pin=a.pin, pair=not a.no_pair)
    try:
        address = transport.connect()
        up = BleUpdater(transport, a.manufacturer, verbose=a.verbose)
        if a.command == "info":
            i, s = up.device_info(), up.info()
            print(f"Device {address}, SN {i['serial']:08X}, mode {s['mode']}, BLE payload {transport.payload()} bytes")
            print(f"Bootloader {version_text(s['boot_version'])}, application {version_text(s['app_version'])} "
                  f"({s['app_length']} bytes), image valid {s['image_valid']}, ECC fault {s['ecc_fault']}")
        elif a.command == "flash":
            with open(a.image, "rb") as fh:
                data = fh.read()
            parse_image(data)
            try:
                up.flash(data)
            except KeyboardInterrupt:
                print("Interrupted, sending ABORT. The device stays in the bootloader until a new update.")
                up.abort()
                return 2
        elif a.command == "enter":
            up.enter()
            print(f"Bootloader active: {up.info()['mode']}")
        elif a.command == "boot":
            up.boot()
            print(f"Device back: {up.info()['mode']}")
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
