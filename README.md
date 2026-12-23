# Klanghafen

The core for audio plugins. *Klanghafen* is German for "sound harbour". In code it is `hafen`.

    cmake -B build
    cmake --build build --target HafenGain validator -j
    build/bin/Release/validator build/VST3/Release/HafenGain.vst3

## Status

- [x] VST3 stereo effect, parameters, saved state (macOS)
- [ ] WebAssembly sandbox for plugin sound code (not sandboxed yet)
- [ ] WebView editor with a JS/C++ bridge
- [ ] MIDI, instruments, sidechain
- [ ] Sample-accurate automation
- [ ] Audio Unit
- [ ] Windows, Linux
- [ ] License (not chosen yet)
