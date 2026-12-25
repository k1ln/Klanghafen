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

## What else an app can do

Only plugins with a pool have these.

```js
await hafen.loadSample([left, right], 48000);   // Float32Arrays, for code that takes a sample
await hafen.store.set('theme', 'dark');         // settings on this computer; get() reads them
await hafen.saveFile('Patch.json', text);       // into Documents/<vendor>, never over a file
hafen.openURL('https://...');                   // in the system's browser, https only
hafen.keepAlive();                              // the page goes on running with the window closed
```

A store key is this plugin's own. `@name` or `@folder/name` is shared by all plugins of the vendor.

`hafen.note(key, velocity)` passes the velocity on unchanged, so a page can tell its code more with
it than loudness.

A page that shows someone else's HTML puts it in a frame with `sandbox="allow-scripts"`. Such a
frame cannot call the plugin: your page decides what to pass on.

## A product from your app

```js
const { ok, message } = await hafen.exportProduct({ name: 'Warm Room', vendor: 'Me', document: text });
```

makes a copy of the plugin with that name and its own ids, in a new folder on the desktop. It
starts with the code and knob values it has now and with `text` as its document, so your page can
show only the product there. It takes the formats that are installed (VST3, Audio Unit, CLAP) and
leaves out the compiler pack. The copy keeps its settings, files and user presets to itself,
under its vendor and name. On a Mac it is signed with the Developer ID in the keychain, or for
that Mac only; it is not notarized. A plugin that is one file (CLAP on Windows and Linux) cannot
be copied.

## Taking over an existing plugin

These are for a plugin.json with a pool.

| Key | What |
|---|---|
| `vendor`, `version` | What the DAW shows |
| `au_manufacturer`, `au_manufacturer_name` | The Audio Unit's maker: four letters, and the name |
| `output_name` | The plugin's file name |
| `ui` | More folders whose files join `ui/` |
| `notices` | License files that join the plugin's own list of licenses |
| `resizable` | The window can be resized |
| `juce` | `{ "manufacturer", "code", "param_prefix" }` of a JUCE plugin: DAW projects find this one in its place |
| `native` | C++ of your own, for code with another interface and for old saved states ([core/host/app.h](../core/host/app.h)) |

`vendor`, `version`, `output_name`, `ui` and `resizable` work without a pool too.

## What the project keeps

The knob values, the parameter description, the module and your text (up to 64 MB). If saved code
cannot run, the plugin stays silent and keeps it, so saving again loses nothing.

## Limits

- CLAP, VST3, Audio Unit, standalone and AAX. No LV2 or WebCLAP.
- No presets: they would belong to one version of the code.
- In the browser preview `load` answers `{ ok: false }`, and the other calls above do nothing.
- A loaded sample is not kept in the DAW project: the page loads it again.
