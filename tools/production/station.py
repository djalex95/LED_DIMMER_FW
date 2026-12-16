"""Campertronic SWD station. No option bytes, mass erase or automatic writes."""
import hashlib
import io
import json
import os
import re
import struct
import subprocess
import tempfile
import zipfile
import zlib
from dataclasses import dataclass
from datetime import datetime, timezone
from pathlib import Path

BASE, SIZE, INFO, META, SLOT = 0x08000000, 0x80000, 0xffe0, 0x10000, 0x12000
PRODUCT, REV, MIN_BOOT = 0x4c440061, "0.6.1", 0x10300
# Approved Rev061_Probe.elf, full 512 KiB with erased gaps and tail.
PROBE_SHA = "8aa39640a481179f271a46caf40810939deb9d5c835d927919dfb3fe83472150"
COMMIT = bytes.fromhex("4c444f4b01000000a55ac33c9669f00f")
CLI = Path(os.environ.get("ProgramFiles", r"C:\Program Files")) / "STMicroelectronics/STM32Cube/STM32CubeProgrammer/bin/STM32_Programmer_CLI.exe"
LOG = Path(os.environ.get("LOCALAPPDATA", Path.home())) / "Campertronic/Produktion/flash.jsonl"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def version(v):
    return f"{v >> 16}.{v >> 8 & 255}.{v & 255}"


def digest(data):
    return hashlib.sha256(data).hexdigest()


def vectors(data, address):
    sp, pc = struct.unpack_from("<II", data)
    require(0x20000000 < sp <= 0x20020000 and sp % 8 == 0 and pc & 1
            and address + 8 <= pc - 1 < address + len(data), "Ungültige Startadresse")


def boot_info(data):
    magic, boot, inverse, product = struct.unpack_from("<4I", data, INFO)
    require(magic == 0x54424c44 and boot ^ inverse == 0xffffffff and
            MIN_BOOT <= boot < 0x1000000 and product == PRODUCT,
            "Bootloader oder Platinenrevision unbekannt")
    return boot


@dataclass(frozen=True)
class Package:
    sha: str
    boot: int
    app: int
    image: bytes

    @classmethod
    def load(cls, path):
        path = Path(path)
        require(path.stat().st_size <= 2 * SIZE, "Paket zu groß")
        raw = path.read_bytes()
        sha = digest(raw)
        sums = path.with_name("SHA256SUMS.txt").read_text(encoding="utf-8").splitlines()
        require(f"{sha}  {path.name}" in sums, "Paket stimmt nicht mit SHA256SUMS.txt überein")
        with zipfile.ZipFile(io.BytesIO(raw)) as z:
            require(sorted(z.namelist()) == ["app.ldimg", "boot.bin"] and
                    z.getinfo("boot.bin").file_size == META and
                    56 <= z.getinfo("app.ldimg").file_size <= SIZE - SLOT + 48,
                    "Unzulässiger Paketinhalt")
            loader, update = z.read("boot.bin"), z.read("app.ldimg")
        boot = boot_info(loader)
        require(loader[-16:] == b"\xff"*16, "Paket ist bereits personalisiert")
        header, payload = update[:48], update[48:]
        magic, fmt, product, address, app, minimum, size, crc, hcrc = struct.unpack_from("<4s8I", header)
        require((magic, fmt, product, address) == (b"LDIM", 1, PRODUCT, BASE + SLOT)
                and MIN_BOOT <= minimum <= boot and 0 < app < 0x1000000,
                "Falsche Hardware oder Bootloader-Version")
        require(hcrc == zlib.crc32(header[:32]) and header[36:] == bytes(12)
                and size == len(payload) and crc == zlib.crc32(payload), "CRC oder Länge falsch")
        vectors(loader[:INFO], BASE)
        vectors(payload, address)
        require(path.name == f"LED_Dimmer_hw061_full_v{version(app)}_boot-v{version(boot)}.ldprod"
                and (version(app)+"-dev").encode() not in payload
                and (version(boot)+"-dev").encode() not in loader,
                "Nur unveränderte Release-Pakete für Rev. 0.6.1 zulässig")
        image = loader + header + COMMIT + b"\xff"*(SLOT-META-64) + payload
        return cls(sha, boot, app, image + b"\xff" * (-len(image) % 16))

    code = "2001"
    revision = REV

    def bind(self, uid):
        require(len(uid) == 12 and uid not in (bytes(12), b"\xff"*12), "UID ungültig")
        record = self.image[INFO:INFO+16] + uid
        return self.image[:INFO] + record + struct.pack("<I", zlib.crc32(record)) + self.image[META:]


@dataclass(frozen=True)
class Target:
    probe: str
    uid: bytes
    sha: str
    blank: bool

    @property
    def serial(self):
        return f"{zlib.crc32(self.uid):08X}"


def identify(probe, uid, flash):
    require(len(uid) == 12 and uid not in (bytes(12), b"\xff"*12) and len(flash) == SIZE,
            "Unvollständige Geräteinformationen")
    blank = flash == b"\xff"*SIZE
    sha = digest(flash)
    if not blank and sha != PROBE_SHA:
        boot_info(flash)
        record = flash[INFO:META]
        require(record[16:28] == uid and zlib.crc32(record[:28]) == int.from_bytes(record[28:], "little"),
                "UID oder CRC der gespeicherten Hardwarekennung falsch")
    return Target(probe, uid, sha, blank)


class SWD:
    """Always address a single explicitly selected ST-LINK."""
    code = "2001"

    def finish(self, target):
        pass

    def __init__(self, probe):
        require(re.fullmatch(r"[a-zA-Z0-9]{6,64}", probe), "ST-LINK-Seriennummer fehlt")
        self.probe = probe

    @staticmethod
    def call(*args):
        result = subprocess.run([str(CLI), *args], capture_output=True, timeout=100,
                                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        text = (result.stdout + result.stderr).decode(errors="replace")
        require(result.returncode == 0 and not re.search(r"(?im)^\s*error\s*:", text),
                "CubeProgrammer: " + text[-600:])
        return text

    @classmethod
    def list_probes(cls):
        return re.findall(r"(?im)ST-LINK\s+SN\s*:\s*([A-Z0-9]+)", cls.call("-l", "st-link"))

    def connect(self, *args):
        self.call("-c", "port=SWD", "sn="+self.probe, "mode=UR", "reset=HWrst", "freq=1000", *args)

    def read(self, address, size):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/"read.bin"
            self.connect("-u", hex(address), hex(size), str(path))
            data = path.read_bytes()
            require(len(data) == size, "SWD-Lesefehler")
            return data

    def uid(self):
        # STM32C552xx.h: DBGMCU_IDCODE, FLASH_OPTSR_CUR, UID_BASE, FLASHSIZE_BASE.
        chip = int.from_bytes(self.read(0x44024000, 4), "little") & 0xfff
        require(chip == 0x44e, f"Unerwartete STM32-ID {chip:#x}")
        require(not int.from_bytes(self.read(0x40022050, 4), "little") & 0x80000000,
                "Banktausch ist aktiv")
        info = self.read(0x08fff800, 16)
        require(int.from_bytes(info[12:14], "little") == 512, "512 KiB Flash erforderlich")
        return info[:12]

    def inspect(self):
        return identify(self.probe, self.uid(), self.read(BASE, SIZE))

    def write(self, data):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/"production.bin"
            path.write_bytes(data)
            self.connect("-d", str(path), hex(BASE), "-v")


def program(link, target, package, revision, log=LOG):
    require(link.code == package.code and revision.strip() == package.revision,
            "Boardcode oder Revision passt nicht")
    require(link.inspect() == target, "Gerät, ST-LINK oder Flash seit Prüfung geändert")
    data = package.bind(target.uid)
    record = dict(probe=target.probe, uid=target.uid.hex(), serial=target.serial,
                  board=package.code, revision=package.revision, boot=version(package.boot), app=version(package.app),
                  package_sha256=package.sha, image_sha256=digest(data), blank=target.blank,
                  previous_sha256=target.sha)
    log.parent.mkdir(parents=True, exist_ok=True)

    def audit(status, error=""):
        with log.open("a", encoding="utf-8") as f:
            f.write(json.dumps(dict(record, time=datetime.now(timezone.utc).isoformat(),
                                    status=status, error=error))+"\n")
            f.flush()
            os.fsync(f.fileno())

    audit("START")
    try:
        require(link.uid() == target.uid, "UID vor Programmierung geändert")
        link.write(data)
        require(link.uid() == target.uid and link.read(BASE, len(data)) == data,
                "SWD-Rücklesen fehlgeschlagen")
        link.finish(target)
        link.connect("-rst")
    except Exception as exc:
        audit("FEHLER", str(exc))
        raise
    audit("VERIFIZIERT")
