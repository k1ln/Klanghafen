# Klanghafen

The core for audio plugins. *Klanghafen* is German for "sound harbour". In code it is `hafen`.

Plugin audio code is compiled to WebAssembly, so you can write it in C, C++, Rust, Zig,
AssemblyScript, Nim or Faust. The contract is one short header: `core/hafen_dsp.h`.

    python3 tools/setup.py        # downloads the compilers into build/tools
    cmake -B build
    cmake --build build -j12
    ctest --test-dir build -j12

You also need CMake, Node.js, and Rust with `rustup target add wasm32-unknown-unknown`.
Linux takes Faust from the distribution (`apt install faust libgtk-3-dev libgtkmm-3.0-dev`).

Each language gives one plugin in `build/plugins/`, as CLAP, VST3 and (on macOS) Audio Unit,
plus a standalone app where it can be built (on macOS this needs full Xcode).

## Status

- [x] One gain example in all seven languages, same output as native code
- [x] CLAP, VST3, AUv2: validators pass on macOS, CLAP renders correctly in REAPER
- [ ] Windows and Linux: built by GitHub Actions, not yet tried in a DAW
- [ ] Hot reload
- [ ] WebView editor (plain HTML)
- [ ] Plugin manifest, MIDI, instruments, sidechain
- [ ] WebCLAP, signing, LV2, AUv3, AAX
- [ ] License (not chosen yet)

## Known limits

- Parameters are hard-coded to one gain.
- Faust smoothers such as `si.smoo` fade in from zero after a restart.
- iOS (AUv3) forbids generating code at run time, so it will need another way to run the wasm.

## License

MIT, see [LICENSE.md](LICENSE.md). The SDKs and runtimes the build downloads keep their own licenses.
