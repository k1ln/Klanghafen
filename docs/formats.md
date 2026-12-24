# What each plugin format gets

Klanghafen plugins are CLAP plugins. VST3 and Audio Unit are made from them by
[clap-wrapper](https://github.com/free-audio/clap-wrapper), so a format can do at most what the
wrapper passes on. A WebCLAP is the CLAP plugin itself compiled to WebAssembly, so it has what
CLAP has, as far as its host supports it.

| From core/hafen_dsp.h | CLAP | WebCLAP | VST3 | Audio Unit (v2) |
|---|---|---|---|---|
| Several buses, sidechain | yes | yes | yes | yes |
| Surround | named layouts | named layouts | named layouts | channel counts only |
| Notes and MIDI in | yes | yes | yes | yes |
| MIDI out | yes | yes | yes | yes |
| Note expression | yes | yes | yes | no |
| Sample accurate automation | yes | yes | yes | depends on the host |
| Latency, tail | yes | yes | yes | yes |
| Offline rendering, song position | yes | yes | yes | yes |

"yes" means the path exists in the code. What has actually been run is listed under Status in the
[README](../README.md): MIDI out, surround, song position and offline rendering are tested only
with the CLAP build. The WebCLAP has been tested for audio, notes, parameters, state and its window.

## Not supported in any format yet

- 64 bit audio. Everything is 32 bit float.
- Channel counts that change at run time: buses are fixed by plugin.json.
- Presets and program lists.
- Parameter groups (VST3 units, AU clumps).
- A resizable window.
- The DAW's context menu on a parameter.
- SysEx and MIDI 2.0.

## Parts of VST3 the wrapper does not have

MIDI learn (`IMidiLearn`), key switches (`IKeyswitchController`), data exchange
(`IDataExchange`), MPE mapping of note expressions (`INoteExpressionPhysicalUIMapping`) and
replacing an older plugin's parameter ids (`IRemapParamID`). Having these would mean changing
clap-wrapper.
