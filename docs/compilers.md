# Compiling while the plugin runs

An app with a [pool](pool.md) can take source code in its window and turn it into a module, in
seven languages: C, C++, Rust, Zig, Go, Nim and D. The compilers come in a **compiler pack**
shipped with the app. (AssemblyScript and Faust have compilers that run in a page.)

```js
await hafen.compilers();                 // ['c', 'cpp', 'rust', 'zig', 'go', 'nim', 'd'], or [] without a pack
const { ok, wasm, log } = await hafen.compile('c', { 'main.c': source });
if (ok) await hafen.load(wasm, params);  // log has the compiler's messages
```

## The pack

    python3 tools/setup.py          # the compilers, into build/tools
    python3 tools/pack.py --zip     # build/compilers, and build/compilers-<system>.tar.xz (.zip on Windows)

It holds what plugins need of each compiler, the sound library and `hafen-compile`, the one program
that runs them. A plugin looks for it, in this order:

1. where `HAFEN_COMPILERS` says,
2. inside itself (`Contents/Resources/compilers`) or in a folder `compilers` beside its file,
3. in the `compilers` folder of its vendor's data folder (on macOS
   `~/Library/Application Support/<vendor>/compilers`).

To ship them with the plugin, so that there is nothing else to install:

    python3 tools/bundle_compilers.py build/compilers "build/plugins/My Synth.vst3" ...

Each bundle then carries about 1.1 GB.
Rust has no Cargo and no third-party crates: the standard library and `hafen_dsp`.

The pack carries the C and C++ libraries already built (`sysroot/`). Zig would otherwise build them
from source on the first compile, which takes minutes on a small machine.

`hafen-compile <pack> <language> <source folder> <out.wasm>` also works by itself, on a server
for example. `python3 core/test/compile_test.py <hafen-compile> <pack>` builds and plays every
starter with nothing but the pack.

## The sandbox

Source can come from anywhere, and some languages run commands (Nim) or read files (C, Rust) while
they compile. So the compilers run with an empty environment and:

| System | What they can reach |
|---|---|
| macOS | The pack, the system, their own work folder and cache. No network. (`sandbox-exec`) |
| Linux | The same, without a network limit on kernels before 6.7. Needs Linux 5.19 or newer with Landlock; without Landlock nothing is compiled (Docker Desktop's kernel has none) |
| Windows | **No file sandbox.** Only Nim is kept from running commands |

The cache outlives a compile. Nim code can write files while it compiles, so Nim's own step gets
a cache that is thrown away.

## Not tried yet

- Inside a DAW that is sandboxed itself (Logic): the compiler's sandbox cannot be nested
