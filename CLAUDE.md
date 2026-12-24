# Klanghafen: guide for AI agents (and people)

Audio plugin framework. Plugin audio code is wasm, written in one of seven languages.
The UI will be plain HTML in the system WebView (not built yet).

## Commands

    python3 tools/setup.py                 # once: compilers into build/tools
    cmake -B build
    cmake --build build -j12
    ctest --test-dir build -R '^dsp_' -j12 # same audio in every language and engine
    cmake --build build --target bench     # CPU cost, runs one at a time
    build/tools/clap-validator validate "$PWD/build/CLAP/HafenGain_c.clap"

## Where things are

| Path | What |
|---|---|
| core/hafen_dsp.h | **The DSP contract.** Read this first. |
| languages/NAME/ | The same gain plugin in one language, plus language.cmake (how to build it) |
| core/host/ | engine_wasmtime.cpp runs a module (development and release), clap_plugin.cpp wraps it |
| core/test/ | dsp_test.cpp, plus filter.c (benchmark) and trap.c (fault containment) |
| cmake/Dsp.cmake | All build rules for the above |
| include/, src/vst3/, examples/ | Older native C++ VST3 path. To be replaced by clap-wrapper. |

## Add a language

1. Create languages/NAME/ with a gain that implements core/hafen_dsp.h.
2. Add language.cmake with one `hafen_dsp(NAME SOURCES ... COMMAND ...)` that writes `${DSP_WASM}`.
3. Add NAME to the foreach list at the end of cmake/Dsp.cmake.

## Rules

- A module imports nothing. The build checks this (cmake/CheckDsp.cmake). If a language's runtime
  pulls in WASI, stub it inside the module (see languages/nim/gain.nim).
- No signal handlers in the plugin: the host DAW owns them. Wasmtime uses explicit checks.
- Wasmtime is linked statically. A signed standalone app needs the JIT entitlements.
- Downloads are pinned by version and SHA-256 in tools/setup.py.
- Work on main.
