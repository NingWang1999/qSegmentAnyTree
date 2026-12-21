"""Install one isolated qSegmentAnyTree release inside WSL2. Requires system Python 3."""
import argparse
import hashlib
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import zipfile

VERSION = "v1.0.0"
KIT = Path(__file__).resolve().parent
BASE = Path.home() / "qsatv2"
ROOT = BASE / "releases" / VERSION
CACHE = BASE / "cache-v1"
PY = ROOT / "runtime/bin/python"
UV = CACHE / "uv-0.14.0"
COMMIT = "40f82a84b61d8b921ef19eecc0dbeec4bb49daa2"
MODEL = "segmentanytreev2_forinstance_v3.pth"
POINTOPS = "pointops-1.0-cp310-cp310-linux_x86_64.whl"
FLASH = "flash_attn-2.8.3+cu12torch2.5cxx11abiFALSE-cp310-cp310-linux_x86_64.whl"
PYG = "https://data.pyg.org/whl/torch-2.5.0%2Bcu121/"
UV_URL = ("https://files.pythonhosted.org/packages/82/2e/71128f4d8235d7d82560f0c9ab305f26880a2122e4402f464dff7aae14f1/"
          "uv-0.14.0-py3-none-manylinux2014_x86_64.manylinux_2_17_x86_64.whl")


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def verify(path, expected):
    if digest(path) != expected:
        raise RuntimeError(f"SHA256 mismatch for {path}. Keep the file for inspection and use a verified copy.")


def download(name, url, checksum):
    target = CACHE / name
    if not target.is_file():
        partial = target.with_name(name + ".partial")
        print("Downloading", name, flush=True)
        subprocess.run(["curl", "--fail", "--show-error", "--location", "--retry", "3",
                        "--connect-timeout", "30", "--proto", "=https", "--continue-at", "-",
                        "--output", str(partial), url], check=True)
        verify(partial, checksum)
        partial.rename(target)
    verify(target, checksum)
    return target


def unpack_model_source():
    src = download("satv2-" + COMMIT + ".zip",
                   "https://codeload.github.com/SmartForest-no/SegmentAnyTreeV2/zip/" + COMMIT,
                   "b97a8c70bb07ee7a2fe5a2fb4cbcd15c12592c717e10233244c963adfc4ce968")
    dest = ROOT / "upstream"
    dest.mkdir(exist_ok=True)
    with zipfile.ZipFile(src) as z:
        for member in z.infolist():
            rel = Path(member.filename).relative_to("SegmentAnyTreeV2-" + COMMIT)
            if member.is_dir() or rel.parts[0] not in {"pointcept", "configs", "segmentanytreev2", "LICENSE"}:
                continue
            output = dest / rel
            if ".." in rel.parts or dest.resolve() not in output.resolve().parents:
                raise RuntimeError("Unexpected upstream path")
            output.parent.mkdir(parents=True, exist_ok=True)
            data = z.read(member)
            if output.exists():
                if output.read_bytes() != data:
                    raise RuntimeError(f"Existing source differs: {output}")
            else:
                output.write_bytes(data)
    weights = download(MODEL, f"https://media.githubusercontent.com/media/SmartForest-no/SegmentAnyTreeV2/{COMMIT}/weights/{MODEL}",
                       "045e1ee817257f04592ee6857da6d1860ff9bb5e640b8b8f91c3184f2b1e7fb0")
    if not (ROOT / "model.pth").exists():
        (ROOT / "model.pth").symlink_to(weights)


def install():
    CACHE.mkdir(parents=True, exist_ok=True)
    ROOT.mkdir(parents=True, exist_ok=True)
    # Each version has its own environment. Reopening a kit in a different
    # folder should not reinstall wheels based on their local download paths.
    if PY.is_file() and (ROOT / "probe.py").is_file() and (ROOT / "worker.py").is_file():
        for name in ("worker.py", "probe.py"):
            verify(ROOT / name, digest(KIT / name))
        print("Existing release found. Rechecking the environment.", flush=True)
        return
    if not shutil.which("curl"):
        raise RuntimeError("Install curl and ca-certificates in Ubuntu first.")
    wheel = KIT / POINTOPS
    if not wheel.exists():
        raise RuntimeError("Pointops wheel is missing. Download the release kit instead of Source code.")
    uv_hash = "e930174cfb1365088be3adfe0c11fc34bf7416696210a38d696fc028c9b0d001"
    if not UV.exists():
        asset = download("uv-0.14.0.whl", UV_URL, "db600d1278ae358b79cad74f956e1e147a9d234303dbf67c2749bb9f0446bb66")
        with zipfile.ZipFile(asset) as z:
            UV.write_bytes(z.read("uv-0.14.0.data/scripts/uv"))
    verify(UV, uv_hash)
    UV.chmod(0o755)
    if not PY.exists():
        subprocess.run([UV, "venv", "--python", "3.10", ROOT / "runtime"], check=True)
    os.environ.setdefault("UV_HTTP_TIMEOUT", "240")
    os.environ.setdefault("UV_HTTP_RETRIES", "4")
    os.environ.setdefault("UV_CONCURRENT_DOWNLOADS", "6")
    base = [UV, "pip", "install", "--python", PY, "--only-binary", ":all:", "--no-deps"]
    print("Setting up PyTorch 2.5.1 + CUDA 12.1 ...", flush=True)
    subprocess.run(base + ["--index-url", "https://download.pytorch.org/whl/cu121", "-r", KIT / "cu121.txt"], check=True)
    subprocess.run(base + ["--index-url", os.environ.get("QSAT_PYPI","https://pypi.org/simple"), "-r", KIT / "python.txt"], check=True)
    wheels = [wheel]
    for pkg, checksum in [
        ("torch_cluster-1.6.3", "b94731f1de52e1e3fd0471bf57b2c1bd8cad5f4ef6a8805a646b30662f353e84"),
        ("torch_scatter-2.1.2", "9092d9be413ec773dc980904b47a709b2a256b2241bcef7ebc81e70e52d67a56"),
    ]:
        name = pkg + "+pt25cu121-cp310-cp310-linux_x86_64.whl"
        wheels.append(download(name, PYG + name.replace("+", "%2B"), checksum))
    wheels.append(download(FLASH, "https://github.com/Dao-AILab/flash-attention/releases/download/v2.8.3/" + FLASH,
                           "c59be18fa934e132e5a405bcca6673af1d9d09a0036a9e081133bc7b7fc2992e"))
    subprocess.run(base + wheels, check=True)
    unpack_model_source()
    for name in ("worker.py", "probe.py"):
        dest = ROOT / name
        if dest.exists():
            verify(dest, digest(KIT / name))
        else:
            shutil.copyfile(KIT / name, dest)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    if platform.machine() != "x86_64" or not sys.platform.startswith("linux"):
        raise RuntimeError("Use Ubuntu x86_64 in WSL2.")
    if os.geteuid() == 0:
        raise RuntimeError("Use a regular Ubuntu account. Do not run this installer with sudo.")
    if not shutil.which("nvidia-smi"):
        raise RuntimeError("No WSL GPU found. Check the Windows NVIDIA driver and WSL2.")
    subprocess.run(["nvidia-smi", "--query-gpu=name,memory.total,memory.free", "--format=csv"], check=True)
    if not args.check:
        install()
    if not PY.is_file():
        raise RuntimeError("Run Install.cmd first.")
    subprocess.run([UV, "pip", "check", "--python", PY], check=True)
    subprocess.run([PY, "-B", ROOT / "probe.py"], cwd=ROOT, check=True)


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, subprocess.CalledProcessError) as exc:
        print("Environment check failed:", exc, file=sys.stderr)
        sys.exit(1)
