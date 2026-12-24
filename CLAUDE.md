# Klanghafen: guide for AI agents (and people)

Audio plugin framework. Plugin audio code is wasm, written in one of seven languages and run
by Wasmtime. CLAP is the core format; clap-wrapper makes VST3, AU and a standalone app from it.
The UI is plain HTML in the system WebView (ui/).

## Commands

    python3 tools/setup.py                 # once: compilers into build/tools
    cmake -B build
    cmake --build build -j12               # plugins land in build/plugins
    ctest --test-dir build -j12            # audio tests, clap-validator, VST3 validator
    cmake --build build --target bench     # CPU cost, runs one at a time
    ./hafen dev c                          # hot reload: DAW and browser preview, until Ctrl+C

`-DHAFEN_LANGUAGES="c;rust"` builds only those, if a compiler is missing.
Audio Units are validated with `auval` after copying the .component into
~/Library/Audio/Plug-Ins/Components (see .github/workflows/build.yml).

## Where things are

| Path | What |
|---|---|
| core/hafen_dsp.h | **The DSP contract.** Read this first. |
| languages/NAME/ | The same gain plugin in one language, plus language.cmake (how to build it) |
| core/host/ | clap_plugin.cpp is the plugin, engine_wasmtime.cpp runs the module, entry.cpp exports it |
| ui/ | The plugin window: plain HTML, no frameworks. hafen.js is its only link to the plugin |
| core/ui/ | The WebView per system (editor_linux.cpp runs it in a helper process), and the ui/ files |
| core/host/gui.cpp, params.h | The CLAP window extension; parameters shared by host, audio and UI |
| core/host/reload.h | Hot reload, only in `HAFEN_DEV=ON` builds (build-dev/) |
| hafen | The developer command (`dev`): build, watch, publish, preview server |
| web/preview/ | Browser preview: the .wasm in an AudioWorklet. Plain HTML and JS |
| core/test/ | dsp_test.cpp, reload_test.cpp, plus filter.c (benchmark) and trap.c (fault containment) |
| cmake/Dsp.cmake | Each language: build the .wasm and test it |
| cmake/Plugin.cmake | hafen_add_plugin(): one .wasm into every format |
| cmake/Sdks.cmake | Pinned CLAP, VST3, AudioUnit SDKs and clap-wrapper |

## Add a language

1. Create languages/NAME/ with a gain that implements core/hafen_dsp.h.
2. Add language.cmake with one `hafen_dsp(NAME SOURCES ... COMMAND ...)` that writes `${DSP_WASM}`.
3. In cmake/Dsp.cmake add a four-character `au_NAME` code; add NAME to HAFEN_LANGUAGES
   in CMakeLists.txt.

## Rules

- The audio thread never loads, compiles or frees a module; `Reloader::take()` only swaps pointers.
- The DSP contract is read in two places: core/host/ and web/preview/worklet.js.
- A module imports nothing. The build checks this (cmake/CheckDsp.cmake). If a language's runtime
  pulls in WASI, stub it inside the module (see languages/nim/gain.nim).
- No signal handlers in the plugin: the host DAW owns them. Wasmtime uses explicit checks.
- Wasmtime is linked statically. A signed standalone app needs the JIT entitlements.
- Keep the VST3 SDK at the version clap-wrapper is written against.
- Downloads are pinned by version and SHA-256 in tools/setup.py.
- Work on main.
- The UI is HTML, CSS and JavaScript only. It must also work in the browser preview, so it talks
  to the plugin through window.hafen and nothing else.
- A push builds Linux and Windows on GitHub. `gh workflow run build.yml` also builds macOS.
