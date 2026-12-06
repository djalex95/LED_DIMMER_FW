#!/usr/bin/env python3
"""Collect the release files of one build with the versions in their names.

Input: a build directory of the application tree configured with
DIMMER_WITH_BOOTLOADER=ON (preset boot_app), after building LED_Dimmer and
DimmerBoot. Output directory (default <build>/release):

  LED_Dimmer_app_v<A>.ldimg                 CAN update image (can_update.py flash)
  LED_Dimmer_app_v<A>_factory.hex           manifest page + application at 0x08010000
                                            (ST-Link, next to an installed bootloader)
  LED_Dimmer_boot_v<B>.hex                  bootloader only (0x08000000..0x0800FFFF)
  LED_Dimmer_full_v<A>_boot-v<B>.hex/.bin   bootloader + manifest + application, for a
                                            new device (.bin starts at 0x08000000)
  LED_Dimmer_debug_v<A>_boot-v<B>.zip       ELF and map files for debugging
  SHA256SUMS.txt                            checksums of all files above

<A> = application version, <B> = bootloader version (app/include/dimmer_version.h).
--dev appends "-dev" to the version in the file names (non-release builds).

Before writing, the script checks that the .ldimg manifest carries the application
version and that the bootloader info block carries the bootloader version.
Standard library only.
"""
import argparse
import hashlib
import pathlib
import struct
import sys
import zipfile

FLASH_BASE = 0x08000000
META_BASE = 0x08010000      # manifest page (boot_image.h BOOT_META_BASE)
BOOT_INFO_ADDR = 0x0800FFE0  # boot_shared.h BOOT_INFO_ADDR
BOOT_INFO_MAGIC = 0x54424C44  # "LDBT"


def version_number(text):
    """'1.2.3' -> 0x00010203 (the numeric form used in manifest and boot info)."""
    major, minor, patch = (int(x) for x in text.split("."))
    return major << 16 | minor << 8 | patch


def read_ihex(path):
    """Reads an Intel HEX file into {address: byte}."""
    data, upper = {}, 0
    for line in pathlib.Path(path).read_text().splitlines():
        line = line.strip()
        if not line:
            continue
        rec = bytes.fromhex(line[1:])
        if sum(rec) & 0xFF:
            raise ValueError(f"{path}: checksum error")
        count, addr, kind = rec[0], rec[1] << 8 | rec[2], rec[3]
        payload = rec[4:4 + count]
        if kind == 0:
            for i, b in enumerate(payload):
                data[upper + addr + i] = b
        elif kind == 4:
            upper = (payload[0] << 8 | payload[1]) << 16
        elif kind == 2:
            upper = (payload[0] << 8 | payload[1]) << 4
        elif kind == 1:
            break
    return data


def write_ihex(path, base, blob):
    """Writes blob at base as Intel HEX; 16-byte lines that are all 0xFF (erased flash) are skipped."""
    out, upper = [], None

    def record(kind, addr, payload):
        rec = bytes([len(payload), addr >> 8 & 0xFF, addr & 0xFF, kind]) + payload
        out.append(":" + (rec + bytes([-sum(rec) & 0xFF])).hex().upper())

    for off in range(0, len(blob), 16):
        chunk = blob[off:off + 16]
        if chunk == b"\xff" * len(chunk):
            continue
        addr = base + off
        if addr >> 16 != upper:
            upper = addr >> 16
            record(4, 0, struct.pack(">H", upper))
        record(0, addr & 0xFFFF, chunk)
    record(1, 0, b"")
    pathlib.Path(path).write_text("\n".join(out) + "\n")


def to_blob(cells, start, end):
    """Byte image of [start, end) from an address map, gaps filled with 0xFF."""
    blob = bytearray(b"\xff" * (end - start))
    for a, b in cells.items():
        if not start <= a < end:
            raise ValueError(f"byte at {a:#010x} outside {start:#010x}..{end:#010x}")
        blob[a - start] = b
    return bytes(blob)


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--build", type=pathlib.Path, required=True, help="CMake build directory (preset boot_app)")
    p.add_argument("--out", type=pathlib.Path, help="output directory (default <build>/release)")
    p.add_argument("--app-version", required=True, help="application version, e.g. 0.2.0")
    p.add_argument("--boot-version", required=True, help="bootloader version, e.g. 1.1.0")
    p.add_argument("--dev", action="store_true", help="non-release build: '-dev' in the file names")
    a = p.parse_args(argv)
    build, out = a.build, a.out or a.build / "release"
    suffix = "-dev" if a.dev else ""
    app, boot = f"v{a.app_version}{suffix}", f"v{a.boot_version}{suffix}"

    need = {name: build / name for name in [
        "LED_Dimmer.elf", "LED_Dimmer.map", "LED_Dimmer.ldimg", "LED_Dimmer.factory.bin",
        "bootloader/DimmerBoot.elf", "bootloader/DimmerBoot.map", "bootloader/DimmerBoot.hex"]}
    missing = [str(v) for v in need.values() if not v.is_file()]
    if missing:
        sys.exit("missing build outputs (build preset boot_app first):\n  " + "\n  ".join(missing))

    # Consistency: file names must tell the truth about the content.
    ldimg = need["LED_Dimmer.ldimg"].read_bytes()
    if ldimg[:4] != b"LDIM" or struct.unpack_from("<I", ldimg, 16)[0] != version_number(a.app_version):
        sys.exit(f"LED_Dimmer.ldimg does not carry application version {a.app_version}")
    boot_cells = read_ihex(need["bootloader/DimmerBoot.hex"])
    boot_blob = to_blob(boot_cells, FLASH_BASE, META_BASE)
    magic, version, inverse = struct.unpack_from("<III", boot_blob, BOOT_INFO_ADDR - FLASH_BASE)
    if magic != BOOT_INFO_MAGIC or version != version_number(a.boot_version) or inverse != version ^ 0xFFFFFFFF:
        sys.exit(f"DimmerBoot.hex info block does not carry bootloader version {a.boot_version}")
    factory = need["LED_Dimmer.factory.bin"].read_bytes()

    out.mkdir(parents=True, exist_ok=True)
    for old in out.glob("LED_Dimmer_*"):
        old.unlink()
    files = []

    def target(name):
        files.append(out / name)
        return out / name

    target(f"LED_Dimmer_app_{app}.ldimg").write_bytes(ldimg)
    write_ihex(target(f"LED_Dimmer_app_{app}_factory.hex"), META_BASE, factory)
    write_ihex(target(f"LED_Dimmer_boot_{boot}.hex"), FLASH_BASE, boot_blob)
    full = boot_blob + factory
    write_ihex(target(f"LED_Dimmer_full_{app}_boot-{boot}.hex"), FLASH_BASE, full)
    target(f"LED_Dimmer_full_{app}_boot-{boot}.bin").write_bytes(full)
    with zipfile.ZipFile(target(f"LED_Dimmer_debug_{app}_boot-{boot}.zip"), "w", zipfile.ZIP_DEFLATED) as z:
        for key in ["LED_Dimmer.elf", "LED_Dimmer.map", "bootloader/DimmerBoot.elf", "bootloader/DimmerBoot.map"]:
            z.write(need[key], pathlib.Path(key).name)
        if (build / "LED_Dimmer.factory.elf").is_file():
            z.write(build / "LED_Dimmer.factory.elf", "LED_Dimmer.factory.elf")
    sums = [f"{hashlib.sha256(f.read_bytes()).hexdigest()}  {f.name}" for f in files]
    (out / "SHA256SUMS.txt").write_text("\n".join(sums) + "\n")
    for f in files + [out / "SHA256SUMS.txt"]:
        print(f"{f.stat().st_size:8d}  {f}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
