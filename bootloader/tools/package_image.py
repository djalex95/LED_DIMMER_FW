"""Package an objcopy binary linked at 0x08012000; no flashing/network access."""
import argparse, pathlib, struct, zlib
BASE=0x08012000          # application slot (BOOT_APP_BASE)
CAPACITY=0x08080000-BASE # bytes up to the end of the 512 KiB flash
# commit record, identical to boot_image.c
COMMIT=b"LDOK\x01\0\0\0\xa5\x5a\xc3\x3c\x96\x69\xf0\x0f"
def package(data, version):
    """Returns the 48-byte manifest header for image data (linked at BASE) with the given version.

    min_boot is fixed to 1.0.0 (0x10000). Raises ValueError for a bad length or
    vector table (wrong link address).
    """
    if not 8 <= len(data) <= CAPACITY:
        raise ValueError("Invalid image length")
    sp, pc = struct.unpack_from("<II",data)
    if not 0x20000000 < sp <= 0x20020000 or sp%8 or not pc&1 or not BASE+8 <= (pc&~1) < BASE+len(data):
        raise ValueError("Image has invalid vectors or was linked for the wrong address")
    h=struct.pack("<4s7I",b"LDIM",1,0x44494d31,BASE,version,0x10000,len(data),zlib.crc32(data))
    return h+struct.pack("<I",zlib.crc32(h))+bytes(12)
def main():
    """Writes <output> (.ldimg = header + image) and <output>.factory.bin
    (manifest page with commit record, padding to 0x08012000, image).
    """
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("binary",type=pathlib.Path);p.add_argument("--version",type=lambda x:int(x,0),required=True)
    p.add_argument("--output",type=pathlib.Path,required=True)
    a=p.parse_args();data=a.binary.read_bytes();header=package(data,a.version)
    a.output.parent.mkdir(parents=True,exist_ok=True)
    a.output.write_bytes(header+data)
    # Factory-only image starts at META_BASE and contains a committed image.
    a.output.with_suffix(".factory.bin").write_bytes(header+COMMIT+bytes([255])*(8192-64)+data)
    print(f"Packaged {len(data)} bytes; version {a.version:#x}")
if __name__=="__main__": main()
