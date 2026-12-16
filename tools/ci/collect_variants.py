"""Verify both outputs of dimmer_release and assemble one GitHub asset set."""
import hashlib
from pathlib import Path
import re
import sys


def collect(root):
    assets = {}
    versions = []
    for kind in ("release", "debug"):
        debug = kind == "debug"
        folder = root / ("ci-" + kind) / "release"
        images = list(folder.glob("*.ldimg"))
        if len(images) != 1:
            raise ValueError(f"{folder}: expected one update image")
        image = images[0]
        match = re.fullmatch(r"LED_Dimmer_app_v(\d+\.\d+\.\d+)(-dev)?\.ldimg", image.name)
        if not match or bool(match[2]) != debug:
            raise ValueError(f"Incorrect filename for {kind}: {image.name}")
        versions.append(match[1])
        payload = image.read_bytes()[48:]
        if ((match[1] + "-dev").encode() in payload) != debug:
            raise ValueError(f"{kind}: unexpected embedded development version")
        if (b"=== LED-Dimmer App " in payload) != debug:
            raise ValueError(f"{kind}: unexpected debug UART banner state")
        for line in (folder / "SHA256SUMS.txt").read_text().splitlines():
            digest, name = line.split("  ", 1)
            if name in assets or Path(name).name != name or ("-dev" in name) != debug:
                raise ValueError(f"Duplicate or unexpected asset: {name}")
            data = (folder / name).read_bytes()
            if hashlib.sha256(data).hexdigest() != digest:
                raise ValueError(f"Checksum mismatch: {name}")
            assets[name] = data
        if image.name not in assets:
            raise ValueError(f"Update missing from checksum list: {image.name}")
    if versions[0] != versions[1]:
        raise ValueError("Different app versions")
    out = root / "publish"
    out.mkdir(exist_ok=True)
    if any(p.name not in assets and p.name != "SHA256SUMS.txt" for p in out.iterdir()):
        raise ValueError("Unexpected files in publish directory; use a clean build directory")
    sums = []
    for name, data in assets.items():
        (out / name).write_bytes(data)
        sums.append(f"{hashlib.sha256(data).hexdigest()}  {name}")
    (out / "SHA256SUMS.txt").write_bytes(("\n".join(sums) + "\n").encode())
    print(f"Verified {len(assets)} files for v{versions[0]} in {out}")


if __name__ == "__main__":
    collect(Path(sys.argv[1]))
