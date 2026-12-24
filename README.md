# Klanghafen

The core for audio plugins. *Klanghafen* is German for "sound harbour". In code it is `hafen`.

Plugin audio code is compiled to WebAssembly, so you can write it in C, C++, Rust, Zig,
AssemblyScript, Nim or Faust. A plugin is a folder with two things:

- **plugin.json**: name, ids, audio buses and parameters
- **the audio code**, which implements one short header: [core/hafen_dsp.h](core/hafen_dsp.h)

The window comes for free, and can be replaced by your own HTML page.

    python3 tools/setup.py        # downloads the compilers into build/tools
    cmake -B build
    cmake --build build -j12
    ctest --test-dir build -j12

You also need CMake, Node.js, and Rust with `rustup target add wasm32-unknown-unknown`.
Linux takes Faust and the WebView from the distribution
(`apt install faust libgtk-3-dev libgtkmm-3.0-dev libwebkit2gtk-4.1-dev`).

Plugins land in `build/plugins/`, as CLAP, VST3 and (on macOS) Audio Unit, plus a standalone app
where it can be built (on macOS this needs full Xcode).

## The examples

| Folder | What it shows |
|---|---|
| [examples/compressor](examples/compressor) (Rust) | sidechain input, latency from lookahead, choices |
| [examples/synth](examples/synth) (C++) | instrument: notes, per-note expression, pitch bend, tail |
| `languages/*` | the same small gain in each of the seven languages |

To make your own, copy one of these folders into `examples/`, and give it its own `name`, `id`,
`file` and `au_code` in plugin.json. A folder somewhere else is built with
`cmake -B build -DHAFEN_PLUGINS=path/to/folder`.

## plugin.json

```json
{
  "name": "My Compressor",
  "id": "com.example.compressor",
  "file": "MyCompressor",
  "au_code": "MyC1",
  "type": "effect",
  "language": "rust",
  "source": "src/lib.rs",
  "inputs": [{ "name": "Input", "channels": 2 }, { "name": "Sidechain", "channels": 2 }],
  "outputs": [{ "name": "Output", "channels": 2 }],
  "params": [
    { "id": 0, "name": "Threshold", "min": -60, "max": 0, "default": -18, "unit": "dB" },
    { "id": 1, "name": "Key", "labels": ["Input", "Sidechain"] }
  ]
}
```

- `type`: `effect` or `instrument`.
- `inputs`, `outputs`: up to 8 buses of 1 to 16 channels. The first one is the main bus.
- `params`: `id` is what the DSP and saved projects use, so never reuse one. A parameter with
  `labels` is a choice; `"steps": true` makes a whole number.
- `midi_in` (instruments have it), `midi_out`, `window` (`[width, height]`): optional.

## The plugin window

The window is the plain HTML page in [ui/](ui/), shown by the system's own WebView: WebKit on
macOS, WebView2 on Windows, WebKitGTK on Linux. No browser engine is shipped. The page talks to
the plugin through [ui/hafen.js](ui/hafen.js):

    const { name, params } = await hafen.info();   // from plugin.json
    hafen.set(id, value)                           // change a parameter
    hafen.begin(id); hafen.end(id);                // around a drag: one gesture in the DAW
    hafen.onChange((id, value) => ...);            // at the start, and when the DAW changes it

[ui/index.html](ui/index.html) shows a control for every parameter. For your own page, put an
`index.html` into your plugin's `ui/` folder. The files are built into the plugin. Users on Linux need `libwebkit2gtk-4.1-0`; Windows 10 and 11
normally have WebView2 already.

## Develop with hot reload

    ./hafen dev compressor        # Windows: python hafen dev compressor

Takes a plugin folder, or the name of one in `languages/` or `examples/`. It builds a development
plugin, links it into your CLAP folder (a copy on Windows) and watches the folder. Save a file and the plugin in your DAW runs the new code, without being
reloaded. Changes in `ui/` reload the plugin window. http://127.0.0.1:8321 is a browser preview
with the same page and `.wasm`, a sidechain signal and a keyboard; it is not a WebCLAP build.

- A build error leaves the previous version playing. A crash in the DSP gives silence until the
  next good build.
- Each reload starts the DSP afresh: filter and reverb state is lost, and you may hear a click.
- Parameter values are kept.
- A change to plugin.json rebuilds the whole plugin: add it to your DAW project again.
- Development plugins live in `build-dev/`. Never ship them: they load whatever is in
  `build-dev/live/`.

## Status

- [x] One gain example in all seven languages, same output as native code
- [x] CLAP, VST3, AUv2: validators pass on macOS
- [x] Sidechain, several buses, surround, MIDI, note expression, sample accurate automation,
      latency, tail, offline rendering (tested with a small CLAP host)
- [x] Sidechain compressor and synth render correctly in REAPER on macOS, as CLAP and VST3
- [ ] Windows and Linux: built and tested by GitHub Actions, not yet tried in a DAW
- [x] Hot reload in the DAW and a browser preview (tried in REAPER and Chrome on macOS)
- [x] Plugin window in plain HTML (tried in REAPER on macOS)
- [ ] WebCLAP, signing, LV2, AUv3, AAX
- [x] MIT license

## Known limits

- What each plugin format cannot do: [docs/formats.md](docs/formats.md).
- Faust plugins are audio effects only: no notes.
- Faust smoothers such as `si.smoo` fade in from zero after a restart.
- iOS (AUv3) forbids generating code at run time, so it will need another way to run the wasm.

## License

MIT, see [LICENSE.md](LICENSE.md). The SDKs and runtimes the build downloads keep their own licenses.
