# Klanghafen: guide for AI agents (and people)

Audio plugin framework. Plugin audio code is wasm, written in one of nine languages and run
by Wasmtime. CLAP is the core format; clap-wrapper makes VST3, AU and a standalone app from it,
core/lv2/ makes LV2.
The UI is plain HTML in the system WebView (ui/).

## Commands

    python3 tools/setup.py                 # once: compilers into build/tools
    cmake -B build
    cmake --build build -j12               # plugins land in build/plugins
    ctest --test-dir build -j12            # audio tests, clap-validator, VST3 validator
    cmake --build build --target bench     # CPU cost, runs one at a time
    ./hafen new my-synth -l zig -t synth   # a new plugin in plugins/, from a starter
    ./hafen dev my-synth                   # hot reload: DAW and browser preview, until Ctrl+C
    ./hafen check my-synth --json          # build the wasm and play it: errors, silence, NaN
    ./hafen edit my-synth                  # dev, and the editor in the browser
    ./hafen vscode                         # the VS Code extension (vscode/)
    ./hafen sign my-synth                  # macOS: signed, notarized zip in build-release/dist

`-DHAFEN_LANGUAGES="c;rust"` builds only those, if a compiler is missing.
`-DHAFEN_PLUGINS="examples/synth"` builds only that plugin.
`-DHAFEN_AAX=ON` adds AAX (macOS, Windows). Avid's SDK is GPL3 or commercial, so it is off.
Audio Units are validated with `auval` after copying the .component into
~/Library/Audio/Plug-Ins/Components (see .github/workflows/build.yml).

## After changing audio code

Run `./hafen check NAME --json` (NAME: a folder, a name in plugins/ or examples/, or `rust/synth`
and so on). It needs no DAW and no ears, exits 0 only if all is well, and names compile errors with
file and line. `--wav out.wav` writes the sound. Do not report audio code as working without it.
Do not run `hafen dev` or `edit` to test: they run until stopped.

## Where things are

| Path | What |
|---|---|
| core/hafen_dsp.h | **The DSP contract.** Read this first. |
| plugins/NAME/ | Your plugins: plugin.json, audio code, optionally ui/ (made by `hafen new`) |
| examples/NAME/ | Bigger ones: compressor (Rust, sidechain and lookahead), synth (C++) |
| languages/NAME/ | language.cmake (how the language is built) and the starters gain/, sidechain/, synth/, pluck/, effects/ |
| lib/ | The sound library, one copy per language (not Faust). docs/library.md lists the blocks: use them before writing your own |
| tools/manifest.py | Reads plugin.json; writes the C++ header and the CMake values |
| tools/vibeplugin.py | `hafen import`: a VibePlugin plugin into plugins/ (ui/vstai.js serves its page) |
| core/host/ | clap_plugin.cpp (lifecycle, parameters, state), process.cpp (events, audio), ports.cpp (buses) |
| core/host/engine*.cpp | Runs the module: Wasmtime, compiled in (WebCLAP), and native code for tests |
| ui/ | The default plugin window: plain HTML. hafen.js is the only link to the plugin; kit.js has ready controls (docs/ui.md) |
| core/ui/ | The WebView per system (editor_linux.cpp runs it in a helper process), and the page files |
| core/lv2/ | LV2: a small CLAP host around the plugin (plugin.cpp) and its window (ui.cpp) |
| tools/lv2.py | Writes LV2's description files; the port numbers come from tools/manifest.py |
| core/host/gui.cpp, params.h | The CLAP window extension; parameters shared by host, audio and UI |
| core/host/webview.cpp | The window of a WebCLAP: the host shows the page |
| core/host/presets.cpp, user_presets.cpp | Factory presets (plugin.json) and the ones saved from the window |
| tools/wclap.py | Builds a WebCLAP: wasm2c on the .wasm, then core/host compiled to wasm with zig |
| core/host/pool.cpp | Plugins with "pool" in plugin.json: audio code replaced while running (docs/pool.md) |
| core/host/services.cpp, app.h | For pool plugins: settings, files and links from the page; C++ a plugin adds itself |
| core/compile/, tools/pack.py | The compiler pack and hafen-compile, its sandboxed build program (docs/compilers.md) |
| core/host/reload.h | Hot reload, only in `HAFEN_DEV=ON` builds (build-dev/) |
| hafen | The developer command (`new`, `dev`, `sign`): build, watch, preview server, release |
| web/preview/ | The editor and preview page: the .wasm in an AudioWorklet, scope, code. Plain HTML and JS |
| tools/preview.py | Its server: the plugin's files, the last build's errors |
| tools/check.mjs | What `hafen check` runs: plays a .wasm and measures it |
| vscode/ | The VS Code extension: runs `hafen dev` and shows that page. Plain JS, no build step |
| docs/ | guide.md for users, status.md, formats.md. The .html files, site/, demo/ and img/ are the website: generated, do not edit |
| web/site/ | The website's sources (GitHub Pages): `python3 tools/site.py` writes docs/, `node web/site/shots.mjs` the screenshots |
| core/test/ | plugin_test.cpp: a small CLAP host; wclap_test.mjs: a small WebCLAP host; lv2_test.cpp and lv2_ui_test.cpp: LV2 hosts; template_test.cpp: the starters; dsp, reload, window |
| docs/formats.md | What VST3 and Audio Unit cannot do here |
| docs/simd.md | SIMD is on in every language. Read it before writing a reverb: four delay lines at a time |
| cmake/Dsp.cmake | Every folder with a plugin.json: build the .wasm and the plugin |
| cmake/Plugin.cmake | hafen_add_plugin(): one .wasm into every format |
| cmake/Sdks.cmake | Pinned CLAP, VST3, AudioUnit SDKs and clap-wrapper, with three one-line fixes to it |

## Add a plugin

`./hafen new NAME --language L --type gain|sidechain|synth|pluck|effects`, then edit plugins/NAME/. The build
finds it; nothing else is registered anywhere.

## Add a language

1. Create languages/NAME/language.cmake with one `hafen_dsp(${PLUGIN_FILE} COMMAND ...)` that
   writes `${DSP_WASM}` from `${PLUGIN_DIR}`.
2. Write the starters gain/, sidechain/, synth/, pluck/ and effects/, each with a plugin.json like the
   other languages'. The tests expect the same buses, parameters and behaviour.
3. Write the library in lib/NAME and its test module in core/test/library/NAME, and add that to the
   list in cmake/Dsp.cmake.
4. Add NAME to HAFEN_LANGUAGES in CMakeLists.txt.

## Rules

- The audio thread never loads, compiles or frees a module; `Reloader::take()` only swaps pointers.
- The DSP contract is read in three places: core/host/, web/preview/worklet.js and the list of
  types in tools/wclap.py.
- core/host/ is also compiled to wasm (`__wasm__`): no threads, exceptions or files there.
- The contract is complete. Add to it only as a new optional export, so old plugins keep working.
- A module imports nothing. The build checks this (cmake/CheckDsp.cmake). If a language's runtime
  pulls in WASI, stub it inside the module (see languages/nim/gain/gain.nim).
- No signal handlers in the plugin: the host DAW owns them. Wasmtime uses explicit checks.
- Wasmtime is linked statically. A signed standalone app needs the JIT entitlements.
- Keep the VST3 SDK at the version clap-wrapper is written against.
- Downloads are pinned by version and SHA-256 in tools/setup.py.
- Work on main.
- The library sounds the same in every language (core/test/library_test.mjs compares each with C's).
  Change a block in all of them or none.
- The UI is HTML, CSS and JavaScript only. It must also work in the browser preview, so it talks
  to the plugin through window.hafen and nothing else.
- A push builds Linux and Windows on GitHub. `gh workflow run build.yml` also builds macOS.
