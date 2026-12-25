# Klanghafen status

## Status

- [x] Gain, sidechain compressor and synth in all nine languages, each type passing one test
- [x] `hafen new` and `hafen dev`
- [x] CLAP, VST3, AUv2: validators pass on macOS
- [x] Sidechain, several buses, surround, MIDI, note expression, sample accurate automation,
      latency, tail, offline rendering (tested with a small CLAP host)
- [x] Sidechain compressor and synth render correctly in REAPER on macOS, as CLAP and VST3
- [ ] Windows and Linux: built and tested by GitHub Actions, not yet tried in a DAW
- [x] Hot reload in the DAW and a browser preview (tried in REAPER and Chrome on macOS)
- [x] Plugin window in plain HTML (tried in REAPER on macOS)
- [x] WebCLAP (tried in the WebCLAP browser host in Chrome on macOS)
- [x] LV2 (tested with a small LV2 host; compressor and its window tried in REAPER on macOS)
- [x] macOS signing and notarizing (synth and compressor accepted by Apple; the signed copies
      render in REAPER and pass `auval`)
- [ ] AAX: builds, not yet tried in Pro Tools; no sidechain
- [ ] Windows signing, AAX signing, AUv3
- [x] Factory and user presets (tried in REAPER on macOS; Audio Unit presets with a test host)
- [x] Editor in the browser and VS Code extension (tried in Chrome and VS Code on macOS; the
      microphone only with a stand-in, a MIDI keyboard not at all)
- [x] `hafen check`: errors with file and line in all nine languages
- [x] A sound library (oscillators, filters, effects, reverbs, instruments) for eight languages,
      each matching the C version; Faust uses its own. Checked by measurements, not by ear
- [x] Ready controls for the window, with keys and a level meter (all tried in Chrome; knob and
      notes tested in the macOS WebView; not yet tried in a DAW)
- [x] `hafen import` for VibePlugin plugins: all 260 convert and compile, 258 play in `hafen check`
  and two drum machines answer on the drum keys (one page tried in Chrome, none in a DAW)
- [x] Replaceable sound code (`pool`): load, knob names and ranges, samples, saved in the project
      (tested with a small CLAP host and the macOS WebView; not yet in a DAW)
- [x] For apps built on it: settings, saving files, opening links, taking over a JUCE plugin
- [ ] A drag-and-drop window designer
- [x] MIT license

## Known limits

- What each plugin format cannot do: [formats.md](formats.md).
- Faust smoothers such as `si.smoo` fade in from zero after a restart.
- iOS (AUv3) forbids generating code at run time, so it will need another way to run the wasm.
