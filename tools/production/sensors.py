"""LevelSense G0B1KB. Never allocate a correction slot or touch configuration."""
from dataclasses import dataclass
from pathlib import Path
import struct
import tempfile
import zlib

from station import BASE, SWD, Target, digest, require

OTP, META, LIMIT = 0x1fff7000, 0x1e800, 0x1f000
SENSORS = ("1000", "1001", "1003")
BOOT_NAME = "LevelSense_boot_1.1.4.bin"


def slot(code):
    require(code in SENSORS, "Unbekannte Sensorvariante")
    data = struct.pack("<HHB", 0x4857, int(code), ord("A"))
    check = 255
    for byte in data:
        check ^= byte
    return data + bytes((check, 0, 0))


def meta(app):
    return struct.pack("<IIII", 0xb007a99c, len(app), zlib.crc32(app), 0xffffffff)


def checked(folder, name):
    data = (folder/name).read_bytes()
    lines = (folder/"SHA256SUMS.txt").read_text(encoding="utf-8").splitlines()
    require(f"{digest(data)}  {name}" in lines, "Prüfsumme falsch für " + name)
    return data


@dataclass(frozen=True)
class SensorPackage:
    code: str
    image: bytes
    boot: int = 0x10104
    app: int = 0x20201

    revision = "A"

    def bind(self, uid):
        return self.image

    @property
    def sha(self):
        return digest(self.image)

    @classmethod
    def load(cls, folder, code):
        require(code in SENSORS, "Keine Sensorfreigabe")
        boot = checked(folder, BOOT_NAME)
        app = checked(folder, f"LevelSense_{code}A_2.2.1.bin")
        for data, start, capacity, version in ((boot, BASE, 32768, b"1.1.4"),
                                               (app, BASE+32768, META-32768, b"2.2.1")):
            require(8 <= len(data) <= capacity, "Falsche Partitionsgröße")
            sp, pc = struct.unpack_from("<II", data)
            require(0x20000000 < sp <= 0x20024000 and sp % 8 == 0 and pc & 1
                    and start+8 <= pc-1 < start+len(data) and version in data
                    and version+b"-dev" not in data, "LevelSense-Build passt nicht")
        require((code+"A\x00").encode() in app, "Falsche Sensorvariante")
        return cls(code, (boot.ljust(32768, b"\xff")+app).ljust(META, b"\xff")+meta(app))


@dataclass(frozen=True)
class SensorTarget(Target):
    otp: bytes

    @property
    def serial(self):
        a, b, c = struct.unpack("<III", self.uid)
        x = a ^ b ^ c
        return f"{((x ^ (x >> 21)) & 0x1fffff) or 1:05X}"


class SensorLink(SWD):
    def __init__(self, probe, code):
        super().__init__(probe)
        self.code = code

    def uid(self):
        device = int.from_bytes(self.read(0x40015800, 4), "little") & 0xfff
        require(device == 0x467, "Kein STM32G0B1/G0C1")
        require(int.from_bytes(self.read(0x1fff75e0, 4), "little") & 1023 == 128,
                "128 KiB Flash erforderlich")
        uid = self.read(0x1fff7590, 12)
        require(len(uid) == 12 and uid not in (bytes(12), b"\xff"*12), "UID ungültig")
        return uid

    def inspect(self):
        uid = self.uid()
        otp = self.read(OTP, 128)
        flash = self.read(BASE, 131072)
        blank = otp == b"\xff"*128
        if blank:
            require(flash == b"\xff"*131072, "Flash belegt, OTP leer. Manuell prüfen.")
        else:
            require(otp == slot(self.code) + b"\xff"*120,
                    "OTP abweichend oder mehrere Slots. Keine automatische Korrektur.")
        return SensorTarget(self.probe, uid, digest(flash), blank, otp)

    def first_slot(self, target):
        require(target.blank and self.uid() == target.uid and self.read(OTP, 128) == b"\xff"*128,
                "OTP nicht leer oder Ziel gewechselt")
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/"identity.bin"
            path.write_bytes(slot(self.code))
            self.connect("-d", str(path), hex(OTP), "-v")

    def finish(self, target):
        if target.blank:
            self.first_slot(target)
        require(self.uid() == target.uid and self.read(OTP, 128) == slot(self.code)+b"\xff"*120,
                "OTP-Rücklesen fehlgeschlagen")
