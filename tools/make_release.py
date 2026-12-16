#!/usr/bin/env python3
"""Create revision-specific SWD packages, update files and debug symbols.

Use the rev061_factory preset. Personalization of the last bootloader quadword
requires Campertronic-Production and the connected MCU UID.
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
    p.add_argument("--build", type=pathlib.Path, required=True, help="CMake build directory (preset rev061_factory)")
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
        sys.exit("missing build outputs (build preset rev061_factory first):\n  " + "\n  ".join(missing))

    # Consistency: file names must tell the truth about the content.
    ldimg = need["LED_Dimmer.ldimg"].read_bytes()
    if ldimg[:4] != b"LDIM" or struct.unpack_from("<I", ldimg, 16)[0] != version_number(a.app_version):
        sys.exit(f"LED_Dimmer.ldimg does not carry application version {a.app_version}")
    boot_cells = read_ihex(need["bootloader/DimmerBoot.hex"])
    boot_blob = to_blob(boot_cells, FLASH_BASE, META_BASE)
    magic, version, inverse = struct.unpack_from("<III", boot_blob, BOOT_INFO_ADDR - FLASH_BASE)
    if magic != BOOT_INFO_MAGIC or version != version_number(a.boot_version) or inverse != version ^ 0xFFFFFFFF:
        sys.exit(f"DimmerBoot.hex info block does not carry bootloader version {a.boot_version}")
    if need["LED_Dimmer.factory.bin"].read_bytes()[8192:] != ldimg[48:]:
        sys.exit("Mismatched application outputs")

    out.mkdir(parents=True, exist_ok=True)
    for old in out.glob("LED_Dimmer_*"):
        old.unlink()
    files = []

    def target(name):
        files.append(out / name)
        return out / name

    if struct.unpack_from("<I", boot_blob, 0xffec)[0] != 0x4C440061 or struct.unpack_from("<I",ldimg,8)[0] != 0x4C440061:
        sys.exit("Wrong board product")
    target(f"LED_Dimmer_hw061_app_{app}.ldimg").write_bytes(ldimg)
    with zipfile.ZipFile(target(f"LED_Dimmer_hw061_full_{app}_boot-{boot}.ldprod"), "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("boot.bin",boot_blob)
        z.writestr("app.ldimg",ldimg)

    with zipfile.ZipFile(target(f"LED_Dimmer_hw061_debug_{app}_boot-{boot}.zip"), "w", zipfile.ZIP_DEFLATED) as z:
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
