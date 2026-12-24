# Replaceable sound code

A normal plugin has its audio code built in. A plugin with a **pool** can also take new audio code
while it runs, from its own window. This is for apps that make sound code themselves, such as a
plugin that generates plugins.

```json
{ "name": "My App", "type": "effect", "pool": 64, "params": [ ... ] }
```

```
window (your page)                 plugin                               DAW
  compiles or fetches  ── load ──► swaps the code while audio runs ──►  64 knobs from 0 to 1,
  a .wasm module                   translates each knob to its range    with the code's names
                                   saves code, values and your text ──► in the project
```

- The DAW always sees the same number of knobs, 0 to 1, so automation and projects survive a change
  of code. The loaded code gives them names and real ranges. Knobs it does not use show `-`.
- `params` in plugin.json and the audio code in the folder are what a new instance starts with.
- The buses (channels, sidechain) and whether it is an instrument are fixed by plugin.json. New code
  has to fit them: it follows the same contract ([core/hafen_dsp.h](../core/hafen_dsp.h)) as any
  plugin.

## From the page

```js
await hafen.load(wasm, [                 // bytes of the module, parameters as in plugin.json
    { id: 0, name: 'Drive', min: 0, max: 4, default: 2, unit: 'x' },
    { id: 1, name: 'Mode', labels: ['Soft', 'Hard'] },
]);                                      // { ok: false } if it cannot run: the old code stays
hafen.onCode(() => ...);                 // the code changed: hafen.info() has the new parameters
await hafen.setDocument(text);           // your app's own data, kept in the DAW project
const text = await hafen.document();
```

`id` runs from 0 to pool − 1. `set`, `onChange` and the controls of [kit.js](ui.md) work with the
real ranges, as in any plugin. Without an `onCode` listener the page reloads when the code changes.

## What the project keeps

The knob values, the parameter description, the module and your text (up to 64 MB). If saved code
cannot run, the plugin stays silent and keeps it, so saving again loses nothing.

## Limits

- CLAP, VST3, Audio Unit, standalone and AAX. No LV2 or WebCLAP.
- No presets: they would belong to one version of the code.
- In the browser preview `load` answers `{ ok: false }` and the text is not kept.
- Loading sound files (samples) into the code is not there yet.
