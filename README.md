<div align="center">

# ⚓ Klanghafen

### Write the sound once. Get every plugin.

Audio effects and instruments in nine languages, windows in plain HTML, and hot reload.

**[Website and tutorials](https://k1ln.github.io/Klanghafen/)**: play the example plugins in your browser.

[![build](https://github.com/k1ln/Klanghafen/actions/workflows/build.yml/badge.svg)](https://github.com/k1ln/Klanghafen/actions/workflows/build.yml)
[![license: MIT](https://img.shields.io/badge/license-MIT-5cc8ff.svg)](LICENSE.md)

<img src="docs/images/editor.png" alt="The Klanghafen editor: the source code of a synth, its window, a keyboard and an oscilloscope" width="920">

</div>

## What it is

*Klanghafen* is German for "sound harbour". You write **what it sounds like** in C, C++, Rust,
Zig, AssemblyScript, Nim, Faust, D or Go, and Klanghafen makes it a plugin for your music software.

```mermaid
flowchart LR
    code["🎛️ Your audio code<br/>nine languages"] --> wasm["one .wasm file"]
    page["🖼️ Your window<br/>plain HTML"] --> hafen(("Klanghafen"))
    wasm --> hafen
    hafen --> clap["CLAP"]
    hafen --> vst["VST3"]
    hafen --> au["Audio Unit"]
    hafen --> lv2["LV2"]
    hafen --> web["WebCLAP<br/>in a web page"]
    hafen --> aax["AAX<br/>(untested)"]
```

|  |  |
|---|---|
| ⚡ **Save, and hear it** | The new code plays in your DAW and in the browser, without reloading the plugin. |
| 🔍 **See what you do** | Code, plugin window, oscilloscope, test sounds and keys, in the browser or in VS Code. |
| 🤖 **Made for AI agents too** | One command builds, plays and reports: errors with file and line, silence, broken numbers. |
| 🎹 **Real plugins** | Instruments and effects, sidechain, MIDI, surround, presets, sample accurate automation. |
| 🧱 **Ready blocks** | Oscillators, filters, echo, reverbs, strings: the same in every language. |
| 🎚️ **Ready controls** | Knobs, sliders, XY pad, envelope, keys: `<h-knob param="Cutoff">` and nothing else. |

## Try it

    git clone https://github.com/k1ln/Klanghafen && cd Klanghafen
    python3 tools/setup.py      # the compilers, into build/tools
    ./hafen edit synth          # opens the editor with the example synth

You need Python 3, CMake, a C++ compiler and Node.js. More for some languages and on Linux: see
the [guide](docs/guide.md).

## Read on

| | |
|---|---|
| [Guide](docs/guide.md) | your own plugin, the editor, VS Code, presets, formats, signing |
| [Sound library](docs/library.md) | the ready blocks, and how to chain them in your language |
| [Window](docs/ui.md) | the ready controls, and your own design |
| [Replaceable code](docs/pool.md) | a plugin that takes new sound code while it runs |
| [Compilers](docs/compilers.md) | the compiler pack, for plugins that compile while they run |
| [From VibePlugin](docs/vibeplugin.md) | bring its plugins over with one command |
| [For AI agents](CLAUDE.md) | how the code is laid out, and the rules |
| [Status](docs/status.md) | what works, what was tried where, what is missing |
| [Format limits](docs/formats.md) | what some plugin formats cannot do |

Young project: it is built and tested on macOS, Windows and Linux, and has been tried in a DAW
(REAPER) on macOS only.

## Licenses in your plugins

Every built plugin carries `THIRD_PARTY_LICENSES.txt`, with the texts of Klanghafen and of what is
compiled into it. Pass them on with the plugin. Add your own with `"notices": ["LICENSE"]` in
plugin.json.

*VST is a registered trademark of Steinberg Media Technologies GmbH. Audio Units is a trademark of
Apple Inc. AAX and Pro Tools are trademarks of Avid Technology, Inc.*

