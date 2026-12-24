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
| Factory presets in the plugin window | yes | yes | yes | yes |
| Factory presets in the host's list | if the host reads them | not tried | yes | yes |
| Saving your own, in the plugin window | yes | no | yes | yes |

"yes" means the path exists in the code. What has actually been run is listed under Status in the
[README](../README.md): MIDI out, surround, song position and offline rendering are tested only
with the CLAP build. The WebCLAP has been tested for audio, notes, parameters, state and its window.

## Presets

- Only factory presets reach the host's preset list. The user's own are listed in the plugin window.
- REAPER 7 lists no CLAP presets: it asks the plugin whether it has some, and never reads them.
  Its VST3 version of the same plugin lists them.
- VST3, after a project is reopened or a plugin copied: in REAPER the first preset picked from its
  menu changes nothing, the second works. clap-wrapper ignores that first value on purpose, so
  that a restored project is never overwritten by a preset.
- VST3, after reopening: the host's menu can show the first preset's name although your own
  settings are back.

## Not supported in any format yet

- 64 bit audio. Everything is 32 bit float.
- Channel counts that change at run time: buses are fixed by plugin.json.
- Parameter groups (VST3 units, AU clumps).
- A resizable window.
- The DAW's context menu on a parameter.
- SysEx and MIDI 2.0.

## Parts of VST3 the wrapper does not have

MIDI learn (`IMidiLearn`), key switches (`IKeyswitchController`), data exchange
(`IDataExchange`), MPE mapping of note expressions (`INoteExpressionPhysicalUIMapping`) and
replacing an older plugin's parameter ids (`IRemapParamID`). Having these would mean changing
clap-wrapper.
