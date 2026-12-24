# The plugin window

The window is a plain HTML page, shown by the system's own WebView: WebKit on macOS, WebView2 on
Windows, WebKitGTK on Linux. Without a page of your own, you get one knob or switch per parameter,
the preset bar, a level meter and, for an instrument, a keyboard.

For your own design, put an `index.html` into your plugin's `ui/` folder and use the ready
controls:

```html
<!DOCTYPE html>
<meta charset="utf-8">
<link rel="stylesheet" href="kit.css">
<script src="hafen.js"></script>
<script src="kit.js"></script>
<body>
  <header><h-name></h-name><h-meter></h-meter><h-presets></h-presets></header>
  <h-panel name="Filter">
    <h-knob param="Cutoff"></h-knob>
    <h-knob param="Resonance"></h-knob>
    <h-xy x="Cutoff" y="Resonance"></h-xy>
  </h-panel>
  <h-keyboard></h-keyboard>
</body>
```

That is the whole page: no script of your own. `param` is a parameter's name (or id) from
plugin.json. A wrong name shows in the window, and the console lists the right ones. Set the size
with `"window": [width, height]` in plugin.json.

## The controls

| Element | For | Attributes |
|---|---|---|
| `<h-knob>` | a number | `param`, `label`, `log` |
| `<h-slider>` | a number | `param`, `label`, `log`, `vertical` |
| `<h-toggle>` | on or off (the lowest or highest value) | `param`, `label` |
| `<h-choice>` | a parameter with `labels`, as buttons | `param`, `label` |
| `<h-select>` | the same as a list | `param`, `label` |
| `<h-stepper>` | whole steps, − and + | `param`, `label`, `step` |
| `<h-xy>` | two numbers on one pad | `x`, `y`, `label` |
| `<h-adsr>` | an envelope to drag; any of the four may be left out | `attack`, `decay`, `sustain`, `release`, `label` |
| `<h-controls>` | one control for every parameter | |
| `<h-name>` | the plugin's name | |
| `<h-presets>` | factory presets, and saving your own | |
| `<h-meter>` | the output's level (not in LV2, where it stays hidden) | |
| `<h-keyboard>` | keys for an instrument: mouse, touch and the computer's A to K, Z and X for the octave | `octaves`, `start` |

Layout: `<h-panel name="...">` is a titled box, `<h-row>` puts things side by side, `<header>` is
the top line.

Knobs and sliders: drag (hold Shift for fine steps), use the wheel or the arrow keys, double click
to go back to the default, double click the value to type one (`2.5k` works). Frequencies are
spread so that every octave gets the same room; `log` asks for that on other parameters,
`log="false"` turns it off.

## Your own look

Set the colours in your page, after `kit.css`:

```html
<style>:root { --accent: #5cc8ff; --bg: #101820; }</style>
```

The variables are at the top of [ui/kit.css](../ui/kit.css). `<body class="light">` is the light
theme. A file in your `ui/` folder with the same name as one in [ui/](../ui/) replaces it.

### Ready colour schemes

```html
<link rel="stylesheet" href="themes.css">      <!-- after kit.css -->
<body class="neon-cyberpunk">
```

`bauhaus`, `brutalist`, `color-pop`, `digital-fm`, `glassmorphism`, `hardware-faceplate`,
`header-bars`, `hybrid-indigo`, `minimal`, `modern-flagship`, `mono-flat`, `neon-cyberpunk`,
`pro-tool`, `silver-rack`, `skeuomorphic`, `terminal-phosphor`, `vintage-analog`, `wood-taupe`.
They set colours and corners, from VibePlugin's designs.

## Your own controls

[ui/hafen.js](../ui/hafen.js) is the only link between a page and its plugin. It works the same in
the DAW, the browser preview and a WebCLAP host.

```js
const { name, instrument, params } = await hafen.info();   // from plugin.json
hafen.set(id, value);                          // change a parameter
hafen.begin(id); hafen.end(id);                // around a drag: one gesture in the DAW
hafen.onChange((id, value) => ...);            // at the start, and whenever a value changes
hafen.note(60, 0.8); hafen.note(60, 0);        // play a key of an instrument, and let it go
hafen.onLevel(([left, right]) => ...);         // the output's peak, about 30 times a second
hafen.onDisplay(values => ...);                // 16 numbers from the audio code, if it has hafen_display
await hafen.presets();                         // { factory, user, canSave }
hafen.loadPreset(name, user); hafen.savePreset(name); hafen.deletePreset(name);
```

For step lights, meters or envelope dots, the audio code can export `hafen_display`, which returns
the address of 16 floats it keeps up to date (see [core/hafen_dsp.h](../core/hafen_dsp.h)). LV2
does not carry them.
