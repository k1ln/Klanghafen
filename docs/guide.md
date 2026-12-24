# Klanghafen guide

## Build

Plugin audio code is compiled to WebAssembly, so you can write it in C, C++, Rust, Zig,
AssemblyScript, Nim, Faust, D or Go. A plugin is a folder with two things:

- **plugin.json**: name, ids, audio buses and parameters
- **the audio code**, which implements one short header: [core/hafen_dsp.h](../core/hafen_dsp.h)

The window comes for free, and can be replaced by your own HTML page.

    python3 tools/setup.py        # downloads the compilers into build/tools (about 800 MB)
    cmake -B build
    cmake --build build -j12
    ctest --test-dir build -j12

You also need CMake, Node.js, and Rust with `rustup target add wasm32-unknown-unknown`.
Linux takes Faust and the WebView from the distribution
(`apt install faust libgtk-3-dev libgtkmm-3.0-dev libwebkit2gtk-4.1-dev`). Windows needs 7-Zip for
the setup script. To build only some languages: `-DHAFEN_LANGUAGES="c;rust"`.

Plugins land in `build/plugins/`, as CLAP, VST3, LV2, WebCLAP and (on macOS) Audio Unit, plus a
standalone app where it can be built (on macOS this needs full Xcode).


## Make your own plugin

    ./hafen new my-synth --language zig --type synth      # Windows: python hafen ...
    ./hafen dev my-synth

`new` puts a copy of a starter into `plugins/my-synth/`, with its own name and ids. The build
finds every folder there. `--language` is one of `assemblyscript`, `c`, `cpp`, `d`, `faust`, `go`,
`nim`, `rust` and `zig`; each has the same five starters in `languages/<name>/`:

| `--type` | What you get |
|---|---|
| `gain` | the smallest effect: one input, one parameter |
| `sidechain` | a compressor with a sidechain input |
| `synth` | an instrument: 8 voices, per-note tuning, pitch bend |
| `pluck` | an instrument: plucked strings and a reverb, made of blocks from the library |
| `effects` | drive, filter, echo and reverb in a row, made of blocks from the library |

`ctest` plays every starter in every language; sidechain and synth pass the same test
([template_test.cpp](../core/test/template_test.cpp)).

**You need not write the filters yourself.** Every language has the same
[sound library](library.md): oscillators, envelopes, filters, delays, effects, reverbs and a few
instruments.

Faust is a little different: [languages/faust/arch.c](../languages/faust/arch.c) makes the plugin from
the `.dsp`. `[id:N]` in a label is the parameter's id in plugin.json, and an instrument is one voice
with `freq`, `gain` and `gate`.

D is built as `betterC`: no garbage collector. Go is built by TinyGo, whose collector never frees
memory, so allocate in package variables or `hafen_prepare`, never while audio runs. A Go package
in a folder below your plugin is imported as `hafenplugin/<folder>`.

Swift and C# are not supported.

## The editor

    ./hafen edit my-synth         # Windows: python hafen edit my-synth

This is `hafen dev` (below) plus a page in your browser at http://127.0.0.1:8321:

- **your files**, to change and save (Ctrl/Cmd+S), with build errors marked at their line;
- **your plugin's window**, and "Make my own window", which copies the default page into your
  plugin's `ui/` folder for you to change;
- **a scope**: waveform or spectrum of what goes in and what comes out;
- **for effects**, something to hear: saw, sine, sweep, noise, clicks, an audio file or your
  microphone, pulses or noise as a sidechain, and a bypass switch;
- **for instruments**, keys (mouse, the computer keys A to K, Z and X for the octave) or a MIDI
  keyboard.

A file changed by another program, such as an AI agent, is picked up by the page. It never
overwrites such a change without asking. The server listens on your computer only.

## VS Code

    ./hafen vscode                # builds the extension and installs it

Then open the Klanghafen folder and run **Klanghafen: Open Plugin** from the command palette
(Cmd/Ctrl+Shift+P). The panel beside your code is the same page without the code view, and build
errors appear under Problems. There are also **New Plugin**, **Stop** and **Sign for Release**.
VS Code gives panels no microphone and no MIDI keyboard: the panel's **Open in browser** button
does.

## Check without listening (for AI agents and scripts)

    ./hafen check my-synth --json

Builds the audio code and runs it without a DAW: an effect gets a tone and noise, an instrument a
note. The report has the compile errors with file and line, the loudness, silence, broken numbers
(NaN), crashes, and whether each parameter changes anything. The exit code is 0 only if all is
well. `--wav out.wav` writes what came out. Needs Node.js.

```json
{ "ok": true, "plugin": "HafenSynth", "built": true, "problems": [], "errors": [],
  "warnings": [], "notes": [], "sound": { "peak_db": -14.1, "rms_db": -21.7 } }
```

## Develop with hot reload

    ./hafen dev compressor        # Windows: python hafen dev compressor

Takes a plugin folder, the name of one in `plugins/` or `examples/`, or a starter such as `rust` or
`rust/synth`. It builds a development
plugin, links it into your CLAP folder (a copy on Windows) and watches the folder. Save a file and the plugin in your DAW runs the new code, without being
reloaded. Changes in `ui/` reload the plugin window. The page of `hafen edit` is served here too.
It is not a WebCLAP host: `hafen dev` does not rebuild the WebCLAP.

- A build error leaves the previous version playing. A crash in the DSP gives silence until the
  next good build.
- Each reload starts the DSP afresh: filter and reverb state is lost, and you may hear a click.
- Parameter values are kept.
- A change to plugin.json rebuilds the whole plugin: add it to your DAW project again.
- Development plugins live in `build-dev/`. Never ship them: they load whatever is in
  `build-dev/live/`.

## The examples

| Folder | What it shows |
|---|---|
| [examples/compressor](../examples/compressor) (Rust) | also lookahead: latency the DAW compensates |
| [examples/synth](../examples/synth) (C++) | also saw waves and per-note volume |

A plugin folder somewhere else is built with `cmake -B build -DHAFEN_PLUGINS=path/to/folder`.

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
- `presets`: optional, see below.

## Presets

Factory presets are part of plugin.json. Values are by parameter name; a choice takes its label,
and a parameter you leave out gets its default:

```json
  "presets": [
    { "name": "Gentle", "values": { "Ratio": 2, "Attack": 20 } },
    { "name": "Ducking", "values": { "Threshold": -30, "Ratio": 8, "Key": "Sidechain" } }
  ]
```

They appear in the plugin window, and in the preset list of VST3 and Audio Unit hosts. Add new ones
at the end: those hosts remember a preset by its position.

The window also saves the user's own presets, one small text file each:

| System | Folder |
|---|---|
| macOS | `~/Library/Audio/Presets/Klanghafen/<plugin id>/` |
| Windows | `%APPDATA%\Klanghafen\<plugin id>\` |
| Linux | `~/.local/share/klanghafen/<plugin id>/` |

These are listed in the plugin window only, not in the host's preset list. The browser preview
and WebCLAP cannot save them.

## The plugin window

The window is the plain HTML page in [ui/](../ui/), shown by the system's own WebView: WebKit on
macOS, WebView2 on Windows, WebKitGTK on Linux. No browser engine is shipped. The page talks to
the plugin through [ui/hafen.js](../ui/hafen.js):

    const { name, params } = await hafen.info();   // from plugin.json
    hafen.set(id, value)                           // change a parameter
    hafen.begin(id); hafen.end(id);                // around a drag: one gesture in the DAW
    hafen.onChange((id, value) => ...);            // at the start, and when the DAW changes it
    await hafen.presets();                         // { factory, user, canSave }
    hafen.loadPreset(name, user); hafen.savePreset(name); hafen.deletePreset(name);

[ui/index.html](../ui/index.html) shows a control for every parameter. For your own page, put an
`index.html` into your plugin's `ui/` folder. The files are built into the plugin. Users on Linux need `libwebkit2gtk-4.1-0`; Windows 10 and 11
normally have WebView2 already.

## LV2

Each plugin also becomes a folder `build/plugins/LV2/<file>.lv2/` with the plugin, its window and
the text files that describe them. To use it, copy the folder to `~/.lv2/` (Linux),
`~/Library/Audio/Plug-Ins/LV2/` (macOS) or `%APPDATA%\LV2\` (Windows).

[core/lv2/](../core/lv2) puts LV2 around the CLAP plugin, so audio and events run through the same
code. Factory presets appear in the host's preset list. `-DHAFEN_LV2=OFF` builds without it.

## AAX (Pro Tools)

AAX is not built unless you ask for it:

    cmake -B build -DHAFEN_AAX=ON
    cmake --build build -j12

The plugins land in `build/plugins/` (`build/plugins/AAX/` on Windows), for macOS and Windows.

- **License.** The build then downloads Avid's AAX SDK, which is GPL v3 or
  [Avid's own license](https://developer.avid.com/aax). Plugins you give away as AAX must follow
  one of the two: publish them under the GPL, or agree to Avid's. The rest of Klanghafen stays MIT.
  `-DAAX_SDK_ROOT=<folder>` uses a copy you got from Avid.
- **Pro Tools loads signed plugins only.** Signing needs PACE's tools and an iLok, which you get
  through Avid. Unsigned builds run in the developer version of Pro Tools.
- **Signing**, on a Mac, once you have PACE's `wraptool`:

      export PACE_ACCOUNT=... PACE_WCGUID=...    # from PACE; keep them out of git
      ./hafen sign my-synth --aax                # PACE_PASSWORD too, if wraptool wants it

  This has not run with the real `wraptool`, only with a stand-in.
- **Not tested.** It compiles, and nobody has loaded it into Pro Tools yet.
- **No sidechain yet:** a second input or output is silent in AAX.
- Only plugins with a mono or stereo main bus and one output bus get an AAX.

## WebCLAP

Every plugin is also built as a [WebCLAP](https://github.com/WebCLAP), a CLAP that is itself
WebAssembly and runs in a web page: `build/plugins/WCLAP/<file>.wclap/` and the same as
`<file>.wclap.tar.gz`. It has the same window, shown by the host.

To try one, open it in the WebCLAP project's
[browser-test-host](https://github.com/WebCLAP/browser-test-host) with `?module=<address of the
.tar.gz>`. Another server than the page's own has to allow it (CORS).

A WebCLAP cannot run Wasmtime, so [tools/wclap.py](../tools/wclap.py) turns your `.wasm` into C with
`wasm2c` and compiles it in with the plugin code. Two differences from the native formats:

- A crash in the DSP stops the whole WebCLAP, not only its sound. The web page is not affected.
- WebAssembly cannot switch off denormals, so very quiet tails can cost more CPU.

`-DHAFEN_WCLAP=OFF` builds without it.

## Sign for macOS

    ./hafen sign my-synth --profile <keychain profile>

Builds the plugin for release, signs it with your Developer ID, has Apple notarize it and writes
`build-release/dist/<file>-<version>-macos.zip` with the CLAP, VST3, Audio Unit and LV2. Several
plugins may be named at once. Once per Mac, store the notarizing login in your keychain:

    xcrun notarytool store-credentials hafen --apple-id <you> --team-id <team> --password <app password>

With the profile name `hafen` you can leave `--profile` out. `--no-notarize` only signs.

The plugins run on macOS 11 or newer, on Apple silicon only. Standalone apps are not signed yet.
