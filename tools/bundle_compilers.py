#!/usr/bin/env python3
"""Puts a compiler pack (tools/pack.py) inside built plugins, so that nothing else has to be installed.

    python3 tools/bundle_compilers.py build/compilers "build/plugins/My Synth.vst3" ...

A plugin that is a bundle gets it as Contents/Resources/compilers, one that is a folder (LV2) as
compilers inside it. One that is a single file (CLAP on Windows and Linux) gets a folder compilers
beside it, which plugins in the same folder share. Running it again replaces what is there.

On a Mac each bundle is then signed for this machine only; sign it properly before giving it away.
"""
import shutil
import subprocess
import sys
from pathlib import Path


def target(plugin):
    if (plugin / "Contents").is_dir():
        return plugin / "Contents" / "Resources" / "compilers"
    return (plugin if plugin.is_dir() else plugin.parent) / "compilers"


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    pack, plugins = Path(sys.argv[1]), [Path(p) for p in sys.argv[2:]]
    if not any((pack / name).is_file() for name in ("hafen-compile", "hafen-compile.exe")):
        sys.exit(f"{pack} is no compiler pack: tools/pack.py makes one")
    for plugin in plugins:
        if not plugin.exists():
            sys.exit(f"there is no plugin at {plugin}")
        out = target(plugin)
        shutil.rmtree(out, ignore_errors=True)
        out.parent.mkdir(parents=True, exist_ok=True)
        # On a Mac, copies that take no space of their own until they change.
        if sys.platform == "darwin":
            subprocess.run(["cp", "-Rc", pack, out], check=True)
        else:
            shutil.copytree(pack, out, symlinks=True)
        if sys.platform == "darwin" and (plugin / "Contents").is_dir():
            subprocess.run(["codesign", "--force", "--sign", "-", "--preserve-metadata=entitlements,flags", plugin],
                           check=True, capture_output=True)
        print(f"{plugin.name}: compilers inside" if plugin.is_dir() else f"{plugin.name}: compilers beside it")


if __name__ == "__main__":
    main()
