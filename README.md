# Klanghafen

The core for audio plugins. *Klanghafen* is German for "sound harbour". In code it is `hafen`.

Plugin audio code is compiled to WebAssembly, so you can write it in C, C++, Rust, Zig,
AssemblyScript, Nim or Faust. The contract is one short header: `core/hafen_dsp.h`.

    python3 tools/setup.py        # downloads the compilers into build/tools
    cmake -B build
    cmake --build build -j12
    ctest --test-dir build -j12 -R '^dsp_'

Rust comes from rustup: `rustup target add wasm32-unknown-unknown`.
Each language gives a plugin in `build/CLAP/`, which runs its `.wasm` with Wasmtime.

## Status

- [x] One gain example in all seven languages, same output as native code, run by Wasmtime (macOS)
- [x] CLAP effect, passes clap-validator, renders correctly in REAPER
- [x] Native C++ VST3 (older path, not using wasm yet)
- [ ] VST3, AU, standalone from the CLAP (clap-wrapper), and builds for Windows and Linux
- [ ] Hot reload
- [ ] WebView editor (plain HTML)
- [ ] MIDI, instruments, sidechain, sample-accurate automation for the whole contract
- [ ] WebCLAP, signing, LV2, AUv3, AAX
- [ ] License (not chosen yet)

## Known limits

- Only macOS on Apple Silicon is set up for the wasm builds.
- Parameters are hard-coded to one gain; a plugin manifest is not there yet.
- Faust smoothers such as `si.smoo` fade in from zero after a restart.
- iOS (AUv3) forbids generating code at run time, so it will need another way to run the wasm.
