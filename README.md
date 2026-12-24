# Klanghafen

The core for audio plugins. *Klanghafen* is German for "sound harbour". In code it is `hafen`.

Plugin audio code is compiled to WebAssembly, so you can write it in C, C++, Rust, Zig,
AssemblyScript, Nim or Faust. The contract is one short header: `core/hafen_dsp.h`.

    python3 tools/setup.py        # downloads the compilers into build/tools
    cmake -B build
    cmake --build build -j12
    ctest --test-dir build -j12

You also need CMake, Node.js, and Rust with `rustup target add wasm32-unknown-unknown`.
Linux takes Faust and the WebView from the distribution
(`apt install faust libgtk-3-dev libgtkmm-3.0-dev libwebkit2gtk-4.1-dev`).

Each language gives one plugin in `build/plugins/`, as CLAP, VST3 and (on macOS) Audio Unit,
plus a standalone app where it can be built (on macOS this needs full Xcode).

## The plugin window

The window is the plain HTML page in [ui/](ui/), shown by the system's own WebView: WebKit on
macOS, WebView2 on Windows, WebKitGTK on Linux. No browser engine is shipped. The page talks to
the plugin through [ui/hafen.js](ui/hafen.js):

    hafen.set(index, value)                  // change a parameter
    hafen.begin(index); hafen.end(index);    // around a drag: one gesture in the DAW
    hafen.onChange((index, value) => ...);   // at the start, and when the DAW changes it

The files are built into the plugin. Users on Linux need `libwebkit2gtk-4.1-0`; Windows 10 and 11
normally have WebView2 already.

## Develop with hot reload

    ./hafen dev rust              # Windows: python hafen dev rust

Builds a development plugin, links it into your CLAP folder (a copy on Windows) and watches
`languages/rust/`. Save a file and the plugin in your DAW runs the new code, without being
reloaded. Changes in `ui/` reload the plugin window. http://127.0.0.1:8321 is a browser preview
with the same `ui/` and `.wasm`; it is not a WebCLAP build.

- A build error leaves the previous version playing. A crash in the DSP gives silence until the
  next good build.
- Each reload starts the DSP afresh: filter and reverb state is lost, and you may hear a click.
- Parameter values are kept.
- Development plugins live in `build-dev/`. Never ship them: they load whatever is in
  `build-dev/live/`.

## Status

- [x] One gain example in all seven languages, same output as native code
- [x] CLAP, VST3, AUv2: validators pass on macOS, CLAP renders correctly in REAPER
- [ ] Windows and Linux: built by GitHub Actions, not yet tried in a DAW
- [x] Hot reload in the DAW and a browser preview (tried in REAPER and Chrome on macOS)
- [x] Plugin window in plain HTML (tried in REAPER on macOS as CLAP, VST3 and Audio Unit)
- [ ] Plugin manifest, MIDI, instruments, sidechain
- [ ] WebCLAP, signing, LV2, AUv3, AAX
- [x] MIT license

## Known limits

- Parameters are hard-coded to one gain.
- Faust smoothers such as `si.smoo` fade in from zero after a restart.
- iOS (AUv3) forbids generating code at run time, so it will need another way to run the wasm.

## License

MIT, see [LICENSE.md](LICENSE.md). The SDKs and runtimes the build downloads keep their own licenses.
