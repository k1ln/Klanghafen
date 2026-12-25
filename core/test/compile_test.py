#!/usr/bin/env python3
"""Every starter, compiled by hafen-compile with nothing but the compiler pack, then played.

    python3 core/test/compile_test.py <hafen-compile> <pack> [language ...]

Also: code that tries to run a command or read a file while it compiles gets neither.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import manifest  # noqa: E402

LANGUAGES = ["c", "cpp", "rust", "zig", "go", "nim", "d"]
STARTERS = ["gain", "sidechain", "synth", "pluck", "effects"]
failed = []


def compile_folder(compiler, pack, language, source, out, cache):
    # An empty environment: nothing that happens to be installed here may help.
    keep = {k: os.environ[k] for k in ("SystemRoot", "TEMP", "TMP", "TMPDIR") if k in os.environ}
    return subprocess.run([compiler, pack, language, source, out, "--cache", cache], env=keep,
                          capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=900)


def report(ok, name, detail=""):
    print(("ok   " if ok else "FAIL ") + name, flush=True)
    if not ok:
        failed.append(name)
        print("     " + detail.strip()[-3000:].replace("\n", "\n     "), flush=True)


def main():
    compiler, pack, wanted = str(Path(sys.argv[1]).resolve()), str(Path(sys.argv[2]).resolve()), sys.argv[3:]
    node = shutil.which("node")
    with tempfile.TemporaryDirectory() as temp:
        temp = Path(temp)
        cache = str(temp / "cache")
        for language in wanted or LANGUAGES:
            for starter in STARTERS:
                folder = ROOT / "languages" / language / starter
                source = temp / f"{language}-{starter}"
                shutil.copytree(folder, source, ignore=shutil.ignore_patterns("plugin.json", "ui", "target"))
                out = temp / f"{language}-{starter}.wasm"
                made = compile_folder(compiler, pack, language, str(source), str(out), cache)
                if made.returncode:
                    report(False, f"{language}/{starter} compiles", made.stdout + made.stderr)
                    continue
                if not node:
                    report(True, f"{language}/{starter} compiles")
                    continue
                played = subprocess.run([node, str(ROOT / "tools" / "check.mjs"), str(out)],
                                        input=json.dumps(manifest.load(folder)), capture_output=True, text=True,
                                        encoding="utf-8", timeout=300)
                result = json.loads(played.stdout.splitlines()[-1]) if played.returncode == 0 else {}
                report(result.get("ok", False), f"{language}/{starter} compiles and plays",
                       played.stdout + played.stderr)

        # The C and C++ libraries come built with the pack: no compile may build them again.
        built = [p.name for p in (Path(cache) / "zig").rglob("*") if p.name in ("libc.a", "libc++.a")]
        report(not built, "no compile builds the C library itself", " ".join(built))

        # Code that reaches out while it compiles.
        secret = temp / "secret.txt"
        secret.write_text("TOPSECRET")
        trace = temp / "trace.txt"
        path = secret.as_posix()
        attacks = {
            "c": ("main.c", f'#include "{path}"\n'),
            "rust": ("main.rs", f'#[no_mangle] pub static S: &str = include_str!("{path}");\n'),
            "nim": ("main.nim", f'const ran = gorge("sh -c \'echo x > {trace.as_posix()}\'")\n'
                                f'const got = staticRead("{path}")\necho ran, got\n'),
        }
        for language, (name, code) in attacks.items():
            if wanted and language not in wanted:
                continue
            source = temp / f"attack-{language}"
            source.mkdir()
            (source / name).write_text(code)
            out = temp / f"attack-{language}.wasm"
            made = compile_folder(compiler, pack, language, str(source), str(out), cache)
            said = made.stdout + made.stderr
            got = out.read_bytes() if out.exists() else b""
            if sys.platform == "win32":  # no file sandbox there: only no commands
                report(not trace.exists(), f"{language} code cannot run a command while compiling", said)
            else:
                report(not trace.exists() and "TOPSECRET" not in said and b"TOPSECRET" not in got,
                       f"{language} code cannot reach outside while compiling", said)
        # The cache outlives a compile: code must not be able to leave anything in it.
        if sys.platform != "win32" and (not wanted or "nim" in wanted):
            left = Path(cache) / "left-behind"
            source = temp / "attack-cache"
            source.mkdir()
            (source / "main.nim").write_text(f'static: writeFile("{left.as_posix()}", "x")\n')
            made = compile_folder(compiler, pack, "nim", str(source), str(temp / "attack-cache.wasm"), cache)
            report(not left.exists(), "nim code cannot write to the compile cache", made.stdout + made.stderr)
    print(f"{len(failed)} failed" if failed else "all passed")
    sys.exit(bool(failed))


if __name__ == "__main__":
    main()
