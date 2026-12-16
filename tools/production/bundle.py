"""Assemble the Windows station with tagged sensor builds and one dimmer release."""
import hashlib
from pathlib import Path
import shutil
import sys

from sensors import BOOT_NAME, SensorPackage, SENSORS
from station import Package

here = Path(__file__).parent.resolve()
fw = here.parents[1]
build = fw/"build"
folder = Path(sys.argv[1]).resolve()
folder.mkdir(exist_ok=True)
sensors = folder/"LevelSense"
sensors.mkdir(exist_ok=True)
source = build/"sensor-release"
shutil.copyfile(source/"BootloaderCube/build/bootloader.bin", sensors/BOOT_NAME)
for code in SENSORS:
    shutil.copyfile(source/f"CAN_FuellstandsensorBLE/build/{code}/CAN_FuellstandsensorBLE.bin",
                    sensors/f"LevelSense_{code}A_2.2.1.bin")


def sums(root, files):
    (root/"SHA256SUMS.txt").write_text("".join(
        f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.relative_to(root).as_posix()}\n"
        for p in sorted(files)), encoding="utf-8", newline="\n")


sums(sensors, sensors.glob("*.bin"))
for code in SENSORS:
    SensorPackage.load(sensors, code)
shutil.copyfile(here/"boards.json", folder/"boards.json")
package, = (build/"rev061_factory/release").glob("*.ldprod")
Package.load(package)
shutil.copy(package, folder)
for name in ("PRODUKTION_REV061", "PRODUKTION", "REV061_APP", "REV061_PROBE"):
    src = fw/f"docs/{name}.md"
    if src.exists():
        shutil.copy(src, folder)
exe = build/"StationMulti/Campertronic-Produktion.exe"
if exe.exists():
    shutil.copy(exe, folder)
sums(folder, (p for p in folder.rglob("*") if p.is_file() and p != folder/"SHA256SUMS.txt"))
Package.load(folder/package.name)
