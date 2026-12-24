#!/usr/bin/env python3
"""Downloads the compilers and the CLAP validator into build/tools. Nothing is installed system-wide.

    python3 tools/setup.py

Every download is pinned to a version and a SHA-256. Not downloaded here:
  Rust     from rustup, then: rustup target add wasm32-unknown-unknown
  Faust    on Linux from the distribution (apt install faust), on Windows 7-Zip is needed to unpack it
  Node.js  for AssemblyScript
"""
import hashlib, platform, shutil, subprocess, sys, tarfile, urllib.request, zipfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

TOOLS = Path(__file__).resolve().parent.parent / "build" / "tools"
ASSEMBLYSCRIPT = "0.28.21"

ZIG = "https://ziglang.org/download/0.17.1/zig-"
WABT = "https://github.com/WebAssembly/wabt/releases/download/1.0.42/wabt-1.0.42-"
WASMTIME = "https://github.com/bytecodealliance/wasmtime/releases/download/v52.0.1/wasmtime-v52.0.1-"
NIM = "https://nim-lang.org/download/nim-2.4.4"
FAUST = "https://github.com/grame-cncm/faust/releases/download/2.95.5/Faust-2.95.5-"
VALIDATOR = ("https://github.com/free-audio/clap-validator/releases/download/0.4.1/"
             "clap-validator-0.4.1-127-g152b982-")

PINS = {
    "macos-arm64": {
        "zig": (ZIG + "aarch64-macos-0.17.1.tar.xz", "75f1bc7a1e9852f17ec9a0c1895f767c4ec56d46bc8a834920eece1d0359dd8d"),
        "wabt": (WABT + "macos-arm64.tar.gz", "3f654779b436c628db3ca4323c51538815f5fbc887a6d5f3bb1c18d36281e240"),
        "wasmtime": (WASMTIME + "aarch64-macos-c-api.tar.xz", "225fea0c00601820a3e6a61a6cc1ad7556c48c4aaab18058901470aaf2524fbf"),
        "nim": (NIM + "-macosx_arm64.tar.xz", "5b68349437c9fad75e567863e0f0a5932829fd17a1dd40241cf78ab884056890"),
        "faust": (FAUST + "arm64.dmg", "218cc3882545bf702d84db1075ceb7e02e077884fb4f4b79da005a7a107e4afe"),
        "clap-validator": (VALIDATOR + "macos-15-aarch64.zip", "719a0248ea431718bb7c92c8a0b9a78afa0bb23d692cf452e80973fe8b89282d"),
    },
    "linux-x86_64": {
        "zig": (ZIG + "x86_64-linux-0.17.1.tar.xz", "3581863e3cbcfd0fce0efc682ce7e9e93da96668a977791d356a26d2a7e9b17a"),
        "wabt": (WABT + "linux-x64.tar.gz", "84895407a6bbb80e918f33b16b2fb2206021c150b6bc9ff6f761263a745ab131"),
        "wasmtime": (WASMTIME + "x86_64-linux-c-api.tar.xz", "a700878350b2bd6ac51396504acb7c5ef89817dd8e72f9e8a7be5888396c65e2"),
        "nim": (NIM + "-linux_x64.tar.xz", "8b6b8f7c633d2dd90051dbf22ab3b7cbac24a59d33dcf9a6426dceac2ac4ecd2"),
        "clap-validator": (VALIDATOR + "ubuntu-22.04.zip", "49edadcfb407ea0dd946ce418300e853fbd2660fa4b0d00e4f19ff8eef24ad90"),
    },
    "windows-x86_64": {
        "zig": (ZIG + "x86_64-windows-0.17.1.zip", "b03f477a1943673e02aca0f570e8030dffd536ce1f45cbc4d3326ec31159562e"),
        "wabt": (WABT + "windows-x64.tar.gz", "62f1eb2b51aa57cf0f0b8ba333bf2c72a049930aa9c5de01dcad271c4fe48c88"),
        "wasmtime": (WASMTIME + "x86_64-windows-c-api.zip", "18fea985003c81a45cbd63d705d0009f53ec01675dce560dc8701db0ff020c02"),
        "nim": (NIM + "_x64.zip", "72e44ea4d7e8f93211aa5e4e3f339eda1404f0d557691cf1934aac89e99909ea"),
        "faust": (FAUST + "win64.exe", "2f834c09f59e0af4f541b23a9dc9b6525d0cfd9499989ee3b1754c5876134f7f"),
        "clap-validator": (VALIDATOR + "windows.zip", "d935c3af0a45c3911ea2e900f4aa5d6709dac82bb485f0c4ce28648ab2cd0c10"),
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
    with open(path, "rb") as f:
        digest = hashlib.file_digest(f, "sha256").hexdigest()
    if digest != sha256:
        path.unlink()
        raise RuntimeError(f"{name}: checksum mismatch, got {digest}")
    return path


def extract(archive, into):
    """Unpacks an archive into the folder 'into'."""
    if archive.suffix == ".dmg":
        mount = into.parent / "mount"
        subprocess.run(["hdiutil", "attach", "-nobrowse", "-readonly", "-mountpoint", mount, archive],
                       check=True, stdout=subprocess.DEVNULL)
        try:
            shutil.copytree(next(mount.glob("Faust*")), into, symlinks=True)
        finally:
            subprocess.run(["hdiutil", "detach", mount], check=True, stdout=subprocess.DEVNULL)
    elif archive.suffix == ".exe":  # an installer; 7-Zip unpacks it without running it
        seven = shutil.which("7z") or shutil.which("7z", path=r"C:\Program Files\7-Zip")
        if not seven:
            raise RuntimeError(f"install 7-Zip to unpack {archive.name}")
        subprocess.run([seven, "x", f"-o{into}", "-y", archive], check=True, stdout=subprocess.DEVNULL)
    elif archive.suffix == ".zip":
        if platform.system() == "Darwin":
            subprocess.run(["ditto", "-x", "-k", archive, into], check=True)  # keeps file modes
        else:
            with zipfile.ZipFile(archive) as z:
                z.extractall(into)
    else:
        with tarfile.open(archive) as t:
            t.extractall(into, filter="tar")


def install(item):
    """build/tools/<name>/ gets the archive's content, without its top folder."""
    name, (url, sha256) = item
    dest = TOOLS / name
    if dest.is_dir():
        return f"{name}: already there"
    archive = download(name, url, sha256)
    tmp = TOOLS / f"{name}.tmp"
    shutil.rmtree(tmp, ignore_errors=True)
    tmp.mkdir()
    extract(archive, tmp / "out")
    for inner in list((tmp / "out").glob("*.tar.gz")):  # clap-validator: an archive in an archive
        extract(inner, tmp / "out")
        inner.unlink()
    entries = list((tmp / "out").iterdir())
    top = entries[0] if len(entries) == 1 and entries[0].is_dir() else tmp / "out"
    top.rename(dest)
    shutil.rmtree(tmp, ignore_errors=True)
    return f"{name}: ok"


def assemblyscript():
    dest = TOOLS / "assemblyscript"
    if (dest / "node_modules" / "assemblyscript" / "bin" / "asc.js").exists():
        return "assemblyscript: already there"
    npm = shutil.which("npm")
    if not npm:
        raise RuntimeError("assemblyscript: install Node.js first")
    subprocess.run([npm, "install", "--silent", "--no-audit", "--no-fund", "--ignore-scripts",
                    "--prefix", str(dest), f"assemblyscript@{ASSEMBLYSCRIPT}"], check=True)
    return "assemblyscript: ok"


def main():
    machine = {"AMD64": "x86_64", "aarch64": "arm64"}.get(platform.machine(), platform.machine())
    system = {"Darwin": "macos", "Linux": "linux", "Windows": "windows"}.get(platform.system())
    pins = PINS.get(f"{system}-{machine}")
    if not pins:
        sys.exit(f"No pinned tools for {platform.system()} {platform.machine()} yet.")
    (TOOLS / "downloads").mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(8) as pool:
        jobs = [pool.submit(install, i) for i in pins.items()] + [pool.submit(assemblyscript)]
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
