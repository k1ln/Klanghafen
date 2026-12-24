# Plugins from VibePlugin

```
./hafen import path/to/plugin.vstai          # or a folder with one, several at once
./hafen dev <name>                           # then build and hear it as usual
```

The plugin lands in `plugins/<name>/`. Its sound and its page stay as they were:

| File | What it is |
|---|---|
| `vibe.ts` | the AssemblyScript as VibePlugin had it: change the sound here |
| `plugin.ts` | made by the import: Klanghafen's contract around it |
| `ui/index.html` | the page as it was, plus two script lines |
| `plugin.json` | name, parameters and presets |

[ui/vstai.js](../ui/vstai.js) gives the page its `window.vstai`.

What VibePlugin's host did itself now happens in `plugin.ts`: note numbers become frequencies, the
sustain pedal holds notes, pitch bend and pressure arrive as controllers 128 and 129, and the tempo
is written to parameter slot 63.

What to know:

- Loading sound files (`loadSample`) is not there yet.
- Only AssemblyScript plugins can be imported.
- Each gets the id `com.example.<name>`. Set your own in `plugin.json` before you share it.
- Factory presets show in the DAW and in a small list at the top of the window.
- Step lights and meters do not work in LV2.
