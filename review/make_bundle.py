"""Freeze local firmware and library source plus review evidence; never flash or commit."""
from pathlib import Path
import hashlib, json, shutil, subprocess, zipfile
fw=Path(__file__).resolve().parents[1]
parent=fw.parent;lib=parent/"NMEA2000-STM32";review=fw/"review";art=review/"artifacts"
art.mkdir(exist_ok=True)
def sha(data):return hashlib.sha256(data).hexdigest()
def git(*args):return subprocess.check_output(["git","-C",str(lib),*args])
(review/"nmea-working-tree.patch").write_bytes(git("diff","--binary","HEAD"))
(review/"nmea-status.txt").write_bytes(git("status","--short"))
base=git("rev-parse","HEAD").decode().strip()
allowed={".c",".h",".s",".S",".ld",".cmake",".txt",".md",".py",".ps1",".json",".ioc2",".yml",".yaml",".sh",".ref"}
files=[]
for folder in ["app","bootloader","tests","docs","cmake","generated","user_modifiable","review","tools",".github"]:
    for p in (fw/folder).rglob("*"):
        if not p.is_file():continue
        rel=p.relative_to(fw)
        if any(x.startswith("build") or x in {"__pycache__","artifacts",".vscode",".git"} for x in rel.parts):continue
        if p.name in {"source-manifest.json","artifact-manifest.json","nmea-working-tree.patch","nmea-status.txt"}:continue
        if p.suffix in allowed or p.name=="CMakeLists.txt":files.append(p)
files += [p for p in fw.iterdir() if p.is_file() and (p.suffix in {".md",".ioc2",".cmake",".c",".h",".json"} or p.name in {".gitignore","CMakeLists.txt",".clangd"})]
for name in git("ls-files","-co","--exclude-standard","-z").decode().split("\0"):
    if name and (lib/name).is_file():files.append(lib/name)
files=sorted(set(files))
source_manifest={"date":"2026-12-05","library_base":base,"firmware_git_repository":True,
                 "note":"Source snapshot; build folders intentionally excluded.",
                 "files":{p.relative_to(parent).as_posix():{"sha256":sha(p.read_bytes()),"bytes":p.stat().st_size} for p in files}}
(review/"source-manifest.json").write_text(json.dumps(source_manifest,indent=2)+"\n")
for src,name in [("build-bootloader/DimmerBoot.elf","boot-review.elf"),("build-bootloader/DimmerBoot.map","boot-review.map"),
                 ("build-app-slot/LED_Dimmer.elf","app-slot.elf"),("build-app-slot/LED_Dimmer.map","app-slot.map"),
                 ("build-target/LED_Dimmer.elf","app-standalone.elf"),("build-target/LED_Dimmer.map","app-standalone.map"),
                 ("build-app-slot/LED_Dimmer.bin","app-slot.bin"),("build-app-slot/LED_Dimmer.ldimg","app-slot.ldimg"),
                 ("build-app-slot/LED_Dimmer.factory.bin","app-slot.factory.bin"),
                 ("build-host/Testing/Temporary/LastTest.log","firmware-tests.log")]:
    shutil.copyfile(fw/src,art/name)
shutil.copyfile(lib/"build/Testing/Temporary/LastTest.log",art/"library-tests.log")
artifacts=sorted(p for p in art.iterdir() if p.is_file())
(review/"artifact-manifest.json").write_text(json.dumps({p.relative_to(parent).as_posix():sha(p.read_bytes()) for p in artifacts},indent=2)+"\n")
extra=[review/x for x in ["source-manifest.json","artifact-manifest.json","nmea-working-tree.patch","nmea-status.txt"]]
archive=review/"LED_Dimmer_Review_2026-12-05.zip"
with zipfile.ZipFile(archive,"w",compression=zipfile.ZIP_DEFLATED) as z:
    for p in files+extra+artifacts:z.write(p,p.relative_to(parent).as_posix())
    z.writestr("START_HERE.txt","Start: LED_DIMMER_FW/review/REVIEW_AUFTRAG.md\nBootloader review foundation only; CAN/BLE update transports and hardware flash backend are not implemented. No hardware flashed.\n")
with zipfile.ZipFile(archive) as z:
    assert z.testzip() is None
    for name,entry in source_manifest["files"].items():assert sha(z.read(name))==entry["sha256"]
    for p in artifacts:assert sha(z.read(p.relative_to(parent).as_posix()))==sha(p.read_bytes())
(review/"REVIEW_BUNDLE.sha256").write_text(sha(archive.read_bytes())+"  "+archive.name+"\n")
print(f"Verified review bundle: {len(files)} source files, {len(artifacts)} artifacts, {archive.stat().st_size} bytes")
