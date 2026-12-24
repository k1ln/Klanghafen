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
    ./hafen dev compressor                 # hot reload: DAW and browser preview, until Ctrl+C

`-DHAFEN_LANGUAGES="c;rust"` builds only those, if a compiler is missing.
`-DHAFEN_PLUGINS="examples/synth"` builds only that plugin.
Audio Units are validated with `auval` after copying the .component into
~/Library/Audio/Plug-Ins/Components (see .github/workflows/build.yml).

## Where things are

| Path | What |
|---|---|
| core/hafen_dsp.h | **The DSP contract.** Read this first. |
| examples/NAME/ | A plugin: plugin.json, audio code, optionally ui/. compressor (Rust), synth (C++) |
| languages/NAME/ | The gain plugin in one language, plus language.cmake (how that language is built) |
| tools/manifest.py | Reads plugin.json; writes the C++ header and the CMake values |
| core/host/ | clap_plugin.cpp (lifecycle, parameters, state), process.cpp (events, audio), ports.cpp (buses) |
| core/host/engine*.cpp | Runs the module: Wasmtime, and native code for tests |
| ui/ | The default plugin window: plain HTML. hafen.js is the only link to the plugin |
| core/ui/ | The WebView per system (editor_linux.cpp runs it in a helper process), and the page files |
| core/host/gui.cpp, params.h | The CLAP window extension; parameters shared by host, audio and UI |
| core/host/reload.h | Hot reload, only in `HAFEN_DEV=ON` builds (build-dev/) |
| hafen | The developer command (`dev`): build, watch, publish, preview server |
| web/preview/ | Browser preview: the .wasm in an AudioWorklet. Plain HTML and JS |
| core/test/ | plugin_test.cpp is a small CLAP host; probe/ a plugin for it; dsp, reload and window tests |
| docs/formats.md | What VST3 and Audio Unit cannot do here |
| cmake/Dsp.cmake | Every folder with a plugin.json: build the .wasm and the plugin |
| cmake/Plugin.cmake | hafen_add_plugin(): one .wasm into every format |
| cmake/Sdks.cmake | Pinned CLAP, VST3, AudioUnit SDKs and clap-wrapper |

## Add a plugin

A folder in examples/ with plugin.json (copy one; change name, id, file, au_code) and the audio
code. The build finds it. Nothing else is registered anywhere.

## Add a language

1. Create languages/NAME/ with a gain that implements core/hafen_dsp.h, and its plugin.json.
2. Add language.cmake with one `hafen_dsp(${PLUGIN_FILE} COMMAND ...)` that writes `${DSP_WASM}`
   from `${PLUGIN_DIR}`.
3. Add NAME to HAFEN_LANGUAGES in CMakeLists.txt.

## Rules

- The audio thread never loads, compiles or frees a module; `Reloader::take()` only swaps pointers.
- The DSP contract is read in two places: core/host/ and web/preview/worklet.js.
- The contract is complete. Add to it only as a new optional export, so old plugins keep working.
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
