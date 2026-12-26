#!/usr/bin/env python3
"""Builds a plugin's WebCLAP: the host code of core/host and the DSP module, as one wasm module.

    wclap.py --dsp plugin.wasm --generated <folder> --out <file>.wclap --work <folder>
             --include <folder> ...

--generated holds plugin_manifest.h and ui_files.h. The DSP module goes through wasm2c, so it
may be written in any language. Writes <out>/module.wasm and <out>.tar.gz. CMake runs this."""
import argparse
import gzip
import io
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tarfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
TOOLS = pathlib.Path(os.environ.get("HAFEN_TOOLS", ROOT / "build" / "tools"))
EXE = ".exe" if os.name == "nt" else ""
TARGET = ["-target", "wasm32-wasi"]

# The contract (core/hafen_dsp.h) as wasm2c declares it: result and parameters.
REQUIRED = {
    "hafen_prepare": ("void", "f32"),
    "hafen_output": ("u32", "u32 u32"),
    "hafen_set_param": ("void", "u32 f32"),
    "hafen_process": ("void", "u32"),
}
OPTIONAL = {
    "hafen_input": ("u32", "u32 u32"),
    "hafen_reset": ("void", ""),
    "hafen_note_on": ("void", "u32 u32 u32 f32"),
    "hafen_note_off": ("void", "u32 u32 u32 f32"),
    "hafen_note_expression": ("void", "u32 u32 u32 u32 f32"),
    "hafen_midi": ("void", "u32 u32 u32"),
    "hafen_midi_out": ("u64", "u32"),
    "hafen_transport": ("void", "f64 f64 f64 u32 u32 u32"),
    "hafen_set_offline": ("void", "u32"),
    "hafen_latency": ("u32", ""),
    "hafen_tail": ("u32", ""),
    "hafen_display": ("u32", ""),
}

# wasm2c's runtime includes headers that wasm does not have. It needs nothing from them here:
# memory comes from malloc (WASM_RT_USE_MMAP=0) and traps do not jump (WASM_RT_TRAP_HANDLER).
STUBS = {"setjmp.h": "typedef int jmp_buf[1];\n", "sys/mman.h": ""}


def run(*command):
    result = subprocess.run([str(c) for c in command])
    if result.returncode:
        sys.exit(f"wclap: failed: {' '.join(str(c) for c in command)}")


def exports(header):
    """HAFEN_HAS_<name> for each optional function the module has, after checking the types."""
    found = {}
    for result, name, params in re.findall(r"^(\w+) w2c_dsp_(hafen_\w+)\(w2c_dsp\*(.*)\);$", header, re.M):
        found[name] = (result, " ".join(p.strip() for p in params.split(",") if p.strip()))
    for name, wanted in {**REQUIRED, **OPTIONAL}.items():
        if name in found and found[name] != wanted:
            sys.exit(f"wclap: {name} has the wrong type, see core/hafen_dsp.h")
    for name in REQUIRED:
        if name not in found:
            sys.exit(f"wclap: the DSP module does not export {name}")
    return "".join(f"#define HAFEN_HAS_{n[len('hafen_'):]} 1\n" for n in OPTIONAL if n in found)


def archive(folder):
    """<folder>.tar.gz of the folder's files, the same bytes for the same files."""
    data = io.BytesIO()
    with tarfile.open(fileobj=data, mode="w", format=tarfile.USTAR_FORMAT) as tar:
        for path in sorted(p for p in folder.rglob("*") if p.is_file()):
            info = tarfile.TarInfo(path.relative_to(folder).as_posix())
            info.size = path.stat().st_size
            info.mode = 0o644
            with path.open("rb") as f:
                tar.addfile(info, f)
    pathlib.Path(f"{folder}.tar.gz").write_bytes(gzip.compress(data.getvalue(), mtime=0))


def main():
    args = argparse.ArgumentParser()
    args.add_argument("--dsp", required=True, type=pathlib.Path)
    args.add_argument("--generated", required=True, type=pathlib.Path)
    args.add_argument("--out", required=True, type=pathlib.Path)
    args.add_argument("--work", required=True, type=pathlib.Path)
    args.add_argument("--include", action="append", default=[], type=pathlib.Path, help="CLAP headers")
    args.add_argument("--notices", type=pathlib.Path, help="license texts to put in")
    args = args.parse_args()

    zig = TOOLS / "zig" / f"zig{EXE}"
    wabt = TOOLS / "wabt"
    runtime = wabt / "share" / "wabt" / "wasm2c"
    work = args.work
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)

    run(wabt / "bin" / f"wasm2c{EXE}", args.dsp, "--module-name=dsp", "-o", work / "dsp.c")
    (work / "dsp_exports.h").write_text(exports((work / "dsp.h").read_text()))
    for name, text in STUBS.items():
        (work / name).parent.mkdir(exist_ok=True)
        (work / name).write_text(text)

    defines = ["-DWASM_RT_TRAP_HANDLER=hafen_wasm_trap", "-DWASM_RT_USE_MMAP=0",
               "-DWASM_RT_MEMCHECK_BOUNDS_CHECK=1", "-DWASM_RT_STACK_DEPTH_COUNT=1"]
    includes = [f"-I{p}" for p in (work, wabt / "include", runtime, TOOLS / "simde")]
    host = ROOT / "core" / "host"
    sources = {
        "c": [work / "dsp.c", runtime / "wasm-rt-impl.c", runtime / "wasm-rt-mem-impl.c"],
        "c++": [host / f for f in ("clap_plugin.cpp", "process.cpp", "ports.cpp", "engine.cpp",
                                   "engine_wasm2c.cpp", "webview.cpp", "entry.cpp",
                                   "presets.cpp", "user_presets.cpp", "pool.cpp", "product.cpp",
                                   "menu.cpp")]
               + [ROOT / "core" / "ui" / "files.cpp"],
    }
    host_includes = [f"-I{p}" for p in (ROOT / "core", host, ROOT / "core" / "ui", args.generated, *args.include)]

    objects = []
    for language, files in sources.items():
        for source in files:
            out = work / f"{source.stem}.o"
            if language == "c":
                # wasm2c's C is made to be compiled, not read: its warnings say nothing.
                run(zig, "cc", *TARGET, "-O3", "-msimd128", "-w", *defines, *includes, "-c", source, "-o", out)
            else:
                run(zig, "c++", *TARGET, "-std=c++20", "-O2", "-fno-exceptions", *defines, *includes,
                    *host_includes, "-c", source, "-o", out)
            objects.append(out)

    args.out.mkdir(parents=True, exist_ok=True)
    # What a WebCLAP host needs: clap_entry, malloc, and a function table it can add to.
    run(zig, "c++", *TARGET, "-mexec-model=reactor", "-s", "-Wl,--export=clap_entry", "-Wl,--export=malloc",
        "-Wl,--export-table", "-Wl,--growable-table", "-Wl,-z,stack-size=262144", *objects,
        "-o", args.out / "module.wasm")
    if args.notices:
        shutil.copy2(args.notices, args.out / "THIRD_PARTY_LICENSES.txt")
    archive(args.out)


if __name__ == "__main__":
    main()
