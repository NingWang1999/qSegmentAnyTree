"""Build a release from an explicit allowlist. No training data or local settings."""
import argparse
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
import hashlib
import re

ROOT = Path(__file__).resolve().parents[1]
NAME = "qSegmentAnyTree-v1.0.0-Windows-x64"
WHEEL = "pointops-1.0-cp310-cp310-linux_x86_64.whl"
SOURCES = """Plugin.cpp Plugin.h info.json resources.qrc tree.svg worker.py test_native.cpp
test_worker.py scripts/build.ps1 scripts/build-pointops.sh scripts/package.py
docs/BUILD.md third_party/stable/ccDefaultPluginInterface.h third_party/stable/ccDefaultPluginInterface.cpp
third_party/alpha/ccDefaultPluginInterface.h third_party/alpha/ccDefaultPluginInterface.cpp""".split()
USER_FILES = """Install.cmd Review.cmd Check.cmd Start.cmd README.md LICENSE
THIRD_PARTY.md licenses/CloudCompare.txt licenses/Pointcept.txt licenses/SegmentAnyTreeV2.txt
installer/windows.ps1 installer/setup.py installer/probe.py installer/cu121.txt installer/python.txt""".split()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--wheel", type=Path, required=True)
    parser.add_argument("--out", type=Path, default=ROOT / "dist")
    args = parser.parse_args()
    if args.wheel.name != WHEEL:
        raise ValueError("Unexpected pointops build")
    files = {name: ROOT / name for name in USER_FILES}
    files.update({"source/" + name: ROOT / name for name in SOURCES})
    files["installer/worker.py"] = ROOT / "worker.py"
    files["installer/" + WHEEL] = args.wheel
    for target in ("stable", "alpha"):
        dll = target + "/qSegmentAnyTreeReview.dll"
        files["bin/" + dll] = ROOT / "build" / dll
    forbidden = re.compile(rb"(?i)(?:[A-Z]:[\\/]Users[\\/]|[A-Z]:[\\/][^\\/\s]*PhD[\\/]|/home/[a-z0-9._-]+/|/mnt/[a-z]/Users/|github[_]pat[_]|gh[pousr]_[0-9A-Za-z]{30})")
    with ZipFile(args.wheel) as wheel:
        if wheel.testzip() or any(forbidden.search(wheel.read(f)) for f in wheel.namelist()):
            raise ValueError("Unsafe wheel or local user paths in extension")
    data = {}
    for name, path in files.items():
        payload = path.read_bytes()
        if forbidden.search(payload):
            raise ValueError("Local or credential-like data in " + name)
        if path.suffix in (".cmd", ".ps1"):
            payload = payload.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
        elif path.suffix not in (".whl", ".dll"):
            payload = payload.replace(b"\r\n", b"\n")
        data[name] = payload
    data["SHA256SUMS.txt"] = "".join(
        f"{hashlib.sha256(data[name]).hexdigest()}  {name}\n" for name in sorted(data)
    ).encode("ascii")
    args.out.mkdir(parents=True, exist_ok=True)
    archive = args.out / (NAME + ".zip")
    with ZipFile(archive, "x", compression=ZIP_DEFLATED, compresslevel=9) as z:
        for name, payload in data.items():
            z.writestr(NAME + "/" + name, payload)
    with ZipFile(archive) as z:
        if z.testzip():
            raise RuntimeError("Bad release archive")
    checksum = f"{hashlib.sha256(archive.read_bytes()).hexdigest()}  {archive.name}\n"
    with archive.with_suffix(".zip.sha256").open("x", encoding="ascii", newline="\n") as f:
        f.write(checksum)
    print(checksum.strip())


if __name__ == "__main__":
    main()
