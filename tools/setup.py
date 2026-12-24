#!/usr/bin/env python3
"""Downloads the audio-language compilers into build/tools. Nothing is installed system-wide.

    python3 tools/setup.py

Every download is pinned to a version and a SHA-256. Rust comes from rustup and is
not downloaded here (needs: rustup target add wasm32-unknown-unknown).
Only macOS arm64 is listed so far.
"""
import hashlib, platform, shutil, subprocess, sys, tarfile, urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

TOOLS = Path(__file__).resolve().parent.parent / "build" / "tools"
ASSEMBLYSCRIPT = "0.28.21"

PINS = {
    "macos-arm64": {
        "zig": ("https://ziglang.org/download/0.17.1/zig-aarch64-macos-0.17.1.tar.xz",
                "75f1bc7a1e9852f17ec9a0c1895f767c4ec56d46bc8a834920eece1d0359dd8d"),
        "wabt": ("https://github.com/WebAssembly/wabt/releases/download/1.0.42/wabt-1.0.42-macos-arm64.tar.gz",
                 "3f654779b436c628db3ca4323c51538815f5fbc887a6d5f3bb1c18d36281e240"),
        "wasmtime": ("https://github.com/bytecodealliance/wasmtime/releases/download/v52.0.1/"
                     "wasmtime-v52.0.1-aarch64-macos-c-api.tar.xz",
                     "225fea0c00601820a3e6a61a6cc1ad7556c48c4aaab18058901470aaf2524fbf"),
        "nim": ("https://nim-lang.org/download/nim-2.4.4-macosx_arm64.tar.xz",
                "5b68349437c9fad75e567863e0f0a5932829fd17a1dd40241cf78ab884056890"),
        "faust": ("https://github.com/grame-cncm/faust/releases/download/2.95.5/Faust-2.95.5-arm64.dmg",
                  "218cc3882545bf702d84db1075ceb7e02e077884fb4f4b79da005a7a107e4afe"),
        "clap-validator": ("https://github.com/free-audio/clap-validator/releases/download/0.4.1/"
                           "clap-validator-0.4.1-127-g152b982-macos-15-aarch64.zip",
                           "719a0248ea431718bb7c92c8a0b9a78afa0bb23d692cf452e80973fe8b89282d"),
    },
}


def download(name, url, sha256):
    path = TOOLS / "downloads" / url.rsplit("/", 1)[1]
    if not path.exists():
        part = path.with_suffix(path.suffix + ".part")
        with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "setup"})) as r, \
                open(part, "wb") as f:
            shutil.copyfileobj(r, f, 1 << 20)
        part.rename(path)
    digest = hashlib.file_digest(open(path, "rb"), "sha256").hexdigest()
    if digest != sha256:
        path.unlink()
        raise RuntimeError(f"{name}: checksum mismatch, got {digest}")
    return path


def unpack(name, archive):
    """Unpacks into build/tools/<name>, dropping the archive's top folder."""
    dest = TOOLS / name
    tmp = TOOLS / f"{name}.tmp"
    shutil.rmtree(tmp, ignore_errors=True)
    tmp.mkdir()
    if archive.suffix == ".dmg":
        mount = tmp / "mount"
        subprocess.run(["hdiutil", "attach", "-nobrowse", "-readonly", "-mountpoint", mount, archive],
                       check=True, stdout=subprocess.DEVNULL)
        try:
            root = next(mount.glob("Faust*"))
            shutil.copytree(root, tmp / "out", symlinks=True)
        finally:
            subprocess.run(["hdiutil", "detach", mount], check=True, stdout=subprocess.DEVNULL)
        (tmp / "out").rename(dest)
    else:
        if archive.suffix == ".zip":
            subprocess.run(["ditto", "-x", "-k", archive, tmp / "out"], check=True)  # keeps file modes
            for inner in list((tmp / "out").glob("*.tar.gz")):
                with tarfile.open(inner) as t:
                    t.extractall(tmp / "out", filter="tar")
                inner.unlink()
        else:
            with tarfile.open(archive) as t:
                t.extractall(tmp / "out", filter="tar")
        entries = list((tmp / "out").iterdir())
        (entries[0] if len(entries) == 1 else tmp / "out").rename(dest)
    shutil.rmtree(tmp)


def install(item):
    name, (url, sha256) = item
    if (TOOLS / name).exists():
        return f"{name}: already there"
    unpack(name, download(name, url, sha256))
    return f"{name}: ok"


def assemblyscript():
    dest = TOOLS / "assemblyscript"
    if (dest / "node_modules" / ".bin" / "asc").exists():
        return "assemblyscript: already there"
    subprocess.run(["npm", "install", "--silent", "--no-audit", "--no-fund", "--ignore-scripts",
                    "--prefix", dest, f"assemblyscript@{ASSEMBLYSCRIPT}"], check=True)
    return "assemblyscript: ok"


def main():
    key = {("Darwin", "arm64"): "macos-arm64"}.get((platform.system(), platform.machine()))
    if not key:
        sys.exit(f"No pinned tools for {platform.system()} {platform.machine()} yet.")
    (TOOLS / "downloads").mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(8) as pool:
        jobs = [pool.submit(install, i) for i in PINS[key].items()] + [pool.submit(assemblyscript)]
        failed = False
        for job in jobs:
            try:
                print(job.result())
            except Exception as e:
                print("FAILED:", e)
                failed = True
    sys.exit(failed)


if __name__ == "__main__":
    main()
