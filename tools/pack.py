#!/usr/bin/env python3
"""Puts the compilers a shipped app needs into one folder, without what only other targets use.

    python3 tools/setup.py          # first: downloads the compilers into build/tools
    python3 tools/pack.py           # build/compilers, the pack of this system
    python3 tools/pack.py --zip     # and build/compilers-<system>.tar.xz (.zip on Windows)
    python3 tools/pack.py --languages c,rust    # only these, in build/compilers-c-rust

On a Mac, for others to use it: every program signed, and the pack notarized by Apple.

    python3 tools/pack.py --sign "Developer ID Application: ..." --notarize <keychain profile> --zip

The pack turns source code into a module: hafen-compile (core/compile/) in it runs the compilers. Rust is not taken
from rustup: the pack downloads its own, pinned like the other compilers.
"""
import fnmatch
import hashlib
import os
import platform
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import setup  # noqa: E402  (download, the checksums)

ROOT = Path(__file__).resolve().parent.parent
TOOLS = setup.TOOLS
RUST = "1.95.0"
RUST_URL = "https://static.rust-lang.org/dist/"
RUST_STD = "5587b89ff69623d09e476439d44a24453b4e4ea3d5e0b53a5c0a935151ff3fd1"
RUSTC = {
    "macos-arm64": ("aarch64-apple-darwin", "149e85a285b6eba58eb6c8bdf7deb1b93763890598e62cb635a712e3a8454f04"),
    "linux-x86_64": ("x86_64-unknown-linux-gnu", "8426a3d170a5879f5682f5fbdd024a1779b3951e7baba685af2d6dc32a6dfc15"),
    "windows-x86_64": ("x86_64-pc-windows-msvc", "4cb1f3b578adc6541cbe13a6f85f1fd8c0ce643d90b506a36dee24c680864c67"),
}

# What is left out of each tool: paths below its folder, as patterns. "*" also matches "/".
LEAVE_OUT = {
    "zig": ["doc", "lib/docs", "lib/libtsan", "lib/libc/darwin", "lib/libc/freebsd", "lib/libc/glibc",
            "lib/libc/netbsd", "lib/libc/openbsd", "lib/libc/mingw"],
    "nim": ["bin/atlas*", "bin/nifler*", "bin/nifmake*", "bin/nim-gdb*", "bin/nim_dbg*", "bin/nimble*",
            "bin/nimgrep*", "bin/nimpretty*", "bin/nimsuggest*", "bin/testament*", "compiler", "dist", "doc",
            "examples", "tests", "tools", "web"],
    "ldc": ["bin/dub*", "bin/dustmite*", "bin/rdmd*", "bin/reggae*", "bin/ldc-build-*", "bin/ldc-prof*",
            "bin/ldc-prune-cache*", "bin/ldmd2*", "bin/ddemangle*", "bin/timetrace2txt*", "lib", "lib-*"],
    "tinygo": ["lib/mingw-w64", "lib/nrfx", "lib/musl", "lib/picolibc", "lib/CMSIS", "lib/macos-minimal-sdk",
               "lib/bdwgc", "src/examples"],
    "go": ["test", "api", "doc", "misc", "pkg/tool", "src/cmd", "*_test.go", "*/testdata", "bin/gofmt*"],
    "binaryen": ["include", "bin/wasm-reduce*", "bin/wasm-fuzz*", "bin/wasm-metadce*", "bin/wasm2js*",
                 "bin/wasm-merge*", "bin/wasm-ctor-eval*", "bin/wasm-as*", "bin/wasm-dis*", "bin/wasm-shell*",
                 "bin/wasm-emscripten*", "bin/wasm-split*", "lib/*.a", "lib/cmake"],
}
# The tools each language needs.
NEEDS = {"c": ["zig"], "cpp": ["zig"], "rust": ["rust"], "zig": ["zig"], "go": ["go", "tinygo", "binaryen"],
         "nim": ["nim", "zig"], "d": ["ldc", "zig"]}
# Of zig's C headers, the ones for wasm.
ZIG_HEADERS = ("generic-musl", "wasm-wasi-musl")
RUST_LEAVE_OUT = ["share", "libexec", "etc", "bin/rustdoc*", "bin/rust-gdb*", "bin/rust-lldb*",
                  "lib/*.asan.*", "lib/*.lsan.*", "lib/*.tsan.*", "lib/*.rtsan.*", "lib/rustlib/etc",
                  "lib/rustlib/*/bin/wasm-component-ld*"]


def system():
    machine = {"AMD64": "x86_64", "aarch64": "arm64"}.get(platform.machine(), platform.machine())
    name = {"Darwin": "macos", "Linux": "linux", "Windows": "windows"}.get(platform.system())
    return f"{name}-{machine}"


def copy(source, target, leave_out, keep=lambda path: True):
    """The folder 'source' as 'target', without the paths that match 'leave_out'."""
    for item in sorted(source.iterdir()):
        walk(item, source, target, leave_out, keep)


def walk(item, base, target, leave_out, keep):
    path = item.relative_to(base).as_posix()
    if any(fnmatch.fnmatchcase(path, pattern) for pattern in leave_out) or not keep(path):
        return
    out = target / path
    if item.is_symlink():
        out.parent.mkdir(parents=True, exist_ok=True)
        out.symlink_to(item.readlink())
    elif item.is_dir():
        out.mkdir(parents=True, exist_ok=True)
        for inner in sorted(item.iterdir()):
            walk(inner, base, target, leave_out, keep)
    else:
        out.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(item, out)


def zig_keeps(path):
    parts = path.split("/")
    return len(parts) < 4 or parts[:3] != ["lib", "libc", "include"] or parts[3] in ZIG_HEADERS


def tinygo_keeps(path):
    """No chips: only the file TinyGo looks for to know that this is its own folder."""
    return not path.startswith("src/device/") or path in ("src/device/arm", "src/device/arm/arm.go")


def rust(out, pins):
    triple, sha256 = pins
    downloads = TOOLS / "downloads"
    downloads.mkdir(parents=True, exist_ok=True)
    for archive, digest, inside in (
            (f"rustc-{RUST}-{triple}.tar.xz", sha256, "rustc"),
            (f"rust-std-{RUST}-wasm32-unknown-unknown.tar.xz", RUST_STD, "rust-std-wasm32-unknown-unknown")):
        path = setup.download("rust", RUST_URL + archive, digest)
        tmp = TOOLS / "rust.tmp"
        shutil.rmtree(tmp, ignore_errors=True)
        with tarfile.open(path) as t:
            t.extractall(tmp, **setup.FILTER)
        top = tmp / archive.removesuffix(".tar.xz")
        copy(top / inside, out, RUST_LEAVE_OUT, lambda p: p != "manifest.in")
        for licence in top.glob("LICENSE*"):
            shutil.copy2(licence, out)
        shutil.rmtree(tmp)


# License texts that the downloads of these two do not carry.
LICENSES = {
    "tinygo": ("https://raw.githubusercontent.com/tinygo-org/tinygo/v0.45.0/LICENSE",
               "4cb7d99a97ebd57584ea8398898c4b0bbbcb39662330712b43153efdad308766"),
    "binaryen": ("https://raw.githubusercontent.com/WebAssembly/binaryen/version_133/LICENSE",
                 "64c0d02491e16eced74826440ecd2bcf7722d37fa586faf457b2494293afbffe"),
}

README = """The compiler pack of Klanghafen (https://github.com/k1ln/Klanghafen)

Compilers from C, C++, Rust, Zig, Go, Nim and D to plugin modules, cut to what plugins need,
and the sound library (lib/). Put this folder where the app looks for it, for VibePlugin:

    macOS    ~/Library/Application Support/VibePlugin/compilers
    Windows  %APPDATA%\\VibePlugin\\compilers
    Linux    ~/.config/VibePlugin/compilers

By itself: hafen-compile <this folder> <language> <source folder> <out.wasm>

Each compiler keeps its own license, in its folder: Zig (MIT), Rust (MIT or Apache-2.0),
Go (BSD), TinyGo (BSD), Nim (MIT), LDC (BSD, with LLVM under Apache-2.0), Binaryen (Apache-2.0).
The sound library holds ports of the Synthesis ToolKit: lib/LICENSE-STK.txt. The rest is MIT:
LICENSE.md.
"""


def licenses(out):
    for tool, (url, sha256) in LICENSES.items():
        if not (out / tool).is_dir():
            continue
        path = TOOLS / "downloads" / f"{tool}-{sha256[:8]}-LICENSE"
        if not path.exists():
            part = path.with_name(path.name + ".part")
            setup.fetch(url, part)
            part.replace(path)
        if hashlib.sha256(path.read_bytes()).hexdigest() != sha256:
            path.unlink()
            sys.exit(f"{tool}: its license text is not the one expected")
        shutil.copy2(path, out / tool / "LICENSE")
    shutil.copy2(ROOT / "LICENSE.md", out / "LICENSE.md")
    (out / "README.txt").write_text(README, encoding="utf-8")


# The oldest systems hafen-compile runs on.
TARGETS = {"macos-arm64": "aarch64-macos.11.0", "linux-x86_64": "x86_64-linux-gnu.2.28",
           "windows-x86_64": "x86_64-windows-gnu"}


# What `zig cc` links a module with, per language. It builds these from source the first time it needs
# them; the pack carries them built, so that no compile has to.
SYSROOT = {"c": ["crt1-reactor.o", "libc.a", "libzigc.a", "libcompiler_rt.a"]}
SYSROOT["cpp"] = SYSROOT["c"] + ["libc++.a", "libc++abi.a"]


def sysroot(out, name, kinds):
    """Has zig build the libraries, into an empty cache, and takes them from it. The flags are those
    of hafen-compile (core/compile/hafen_compile.cpp)."""
    exe = ".exe" if name.startswith("windows") else ""
    for kind in kinds:
        wanted = SYSROOT[kind]
        with tempfile.TemporaryDirectory() as temp:
            temp = Path(temp)
            source = temp / f"empty.{kind}"
            source.write_text("", encoding="utf-8")
            flags = ["-std=c++20", "-fno-exceptions", "-fno-rtti"] if kind == "cpp" else []
            cache = str(temp / "cache")
            subprocess.run([out / "zig" / f"zig{exe}", "c++" if kind == "cpp" else "cc", "-target", "wasm32-wasi",
                            "-O3", "-mexec-model=reactor", "-s", "-Wl,--no-entry", *flags, "-o", temp / "empty.wasm",
                            source], check=True, cwd=temp,
                           env={**os.environ, "ZIG_GLOBAL_CACHE_DIR": cache, "ZIG_LOCAL_CACHE_DIR": cache})
            folder = out / "sysroot" / kind
            folder.mkdir(parents=True)
            for library in wanted:
                # Zig may keep the same file twice: as it made it, and as it hands it on.
                found = list((temp / "cache").rglob(library))
                if len({f.read_bytes() for f in found}) != 1:
                    sys.exit(f"sysroot/{kind}: zig made {len(found)} files called {library}, not one and the same")
                shutil.copy2(found[0], folder / library)


def compile_program(out, name):
    exe = ".exe" if name.startswith("windows") else ""
    command = [TOOLS / "zig" / f"zig{exe}", "c++", "-target", TARGETS[name], "-std=c++17", "-O2", "-s",
               "-o", out / f"hafen-compile{exe}", ROOT / "core" / "compile" / "hafen_compile.cpp"]
    subprocess.run(command, check=True)
    for extra in out.glob("*.pdb"):
        extra.unlink()


def main():
    name = system()
    if name not in RUSTC:
        sys.exit(f"No compiler pack for {name} yet.")
    chosen = option("--languages")
    languages = chosen.split(",") if chosen else list(NEEDS)
    if unknown := [one for one in languages if one not in NEEDS]:
        sys.exit(f"No such language: {', '.join(unknown)}. There are: {', '.join(NEEDS)}")
    tools = {tool for one in languages for tool in NEEDS[one]}
    missing = [tool for tool in LEAVE_OUT if tool in tools and not (TOOLS / tool).is_dir()]
    if missing:
        sys.exit(f"Run tools/setup.py first: {', '.join(missing)} is missing.")
    label = "-" + "-".join(languages) if chosen else ""
    out = ROOT / "build" / f"compilers{label}"
    shutil.rmtree(out, ignore_errors=True)
    keeps = {"zig": zig_keeps, "tinygo": tinygo_keeps}
    for tool, leave_out in LEAVE_OUT.items():
        if tool in tools:
            copy(TOOLS / tool, out / tool, leave_out, keeps.get(tool, lambda path: True))
    if "rust" in tools:
        rust(out / "rust", RUSTC[name])
    out.mkdir(parents=True, exist_ok=True)
    licenses(out)

    # What the compiled code is built against: the contract, the sound library and two helpers.
    shutil.copytree(ROOT / "lib", out / "lib")
    shutil.copy2(ROOT / "core" / "hafen_dsp.h", out / "lib" / "hafen_dsp.h")
    shutil.copy2(ROOT / "languages" / "go" / "libm.go", out / "lib" / "go" / "libm.go")

    compile_program(out, name)
    kinds = ["c"] if {"c", "nim", "d"} & set(languages) else []
    sysroot(out, name, kinds + (["cpp"] if "cpp" in languages else []))
    if option("--sign"):
        sign(out, option("--sign"))
    if option("--notarize"):
        notarize(out, option("--notarize"))
    size = sum(f.stat().st_size for f in out.rglob("*") if f.is_file() and not f.is_symlink())
    print(f"{out}: {size >> 20} MB")
    if "--zip" in sys.argv:
        print(archive(out, name + label))


def option(name):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else None


def sign(out, identity):
    """Every program and library of the pack, as macOS wants it from what is downloaded."""
    magic = (bytes.fromhex("cffaedfe"), bytes.fromhex("cefaedfe"), bytes.fromhex("cafebabe"))
    programs = []
    for file in sorted(out.rglob("*")):
        if file.is_file() and not file.is_symlink():
            with open(file, "rb") as f:
                if f.read(4) in magic:
                    programs.append(file)
    for file in programs:
        file.chmod(file.stat().st_mode | 0o200)
        subprocess.run(["codesign", "--force", "--options", "runtime", "--timestamp", "--sign", identity, file],
                       check=True, capture_output=True)
    print(f"signed {len(programs)} programs and libraries", flush=True)


def notarize(out, profile):
    bundle = ROOT / "build" / "compilers-notarize.zip"
    bundle.unlink(missing_ok=True)
    subprocess.run(["ditto", "-c", "-k", "--keepParent", out, bundle], check=True)
    said = subprocess.run(["xcrun", "notarytool", "submit", bundle, "--keychain-profile", profile, "--wait"],
                          capture_output=True, text=True)
    bundle.unlink()
    print(said.stdout + said.stderr, flush=True)
    if said.returncode or "status: Accepted" not in said.stdout:
        sys.exit("Apple did not accept it: xcrun notarytool log <id> says why")


def archive(out, name):
    """The pack as one file: a .zip for Windows, which opens it by itself, else .tar.xz."""
    if name.startswith("windows"):
        path = ROOT / "build" / f"compilers-{name}.zip"
        with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
            for file in sorted(out.rglob("*")):
                if file.is_file():
                    z.write(file, Path("compilers") / file.relative_to(out))
    else:
        path = ROOT / "build" / f"compilers-{name}.tar.xz"
        with tarfile.open(path, "w:xz", preset=6) as t:
            t.add(out, "compilers")
    return f"{path}: {path.stat().st_size >> 20} MB"


if __name__ == "__main__":
    main()
