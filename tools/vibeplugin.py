"""Turns a VibePlugin plugin into a Klanghafen one: a .vstai file, or a folder with one, or a
folder with spec.json, assembly.ts and gui.html.

The audio code and the page stay as they are: plugin.ts puts Klanghafen's contract around the
module, and ui/vstai.js gives the page its window.vstai.
"""
import json
import re

STRIDE = 8192  # VibePlugin's buffers: one channel after the other, this far apart
TEMPO_SLOT = 63  # where VibePlugin's host writes the tempo


def load(source):
    """The plugin's name, params, presets, AssemblyScript and page. Raises ValueError."""
    def text(path):
        return path.read_text(encoding="utf-8")

    if source.is_dir() and all((source / f).is_file() for f in ("spec.json", "assembly.ts", "gui.html")):
        plugin = json.loads(text(source / "spec.json"))
        plugin["assembly"], plugin["html"] = text(source / "assembly.ts"), text(source / "gui.html")
    else:
        files = [source] if source.is_file() else sorted(source.glob("*.vstai"))
        if len(files) != 1:
            raise ValueError("needs a .vstai file, or spec.json, assembly.ts and gui.html")
        plugin = json.loads(text(files[0]))
    if (plugin.get("language") or "assemblyscript") != "assemblyscript":
        raise ValueError(f"written in {plugin['language']}: only AssemblyScript can be imported")
    if not plugin.get("assembly") or not plugin.get("html"):
        raise ValueError("has no source code or no page")
    return plugin


def whole(*numbers):
    return all(float(n) == int(n) for n in numbers)


def manifest(spec, exports, name, file, plugin_id, au_code):
    params, names, by_index = [], set(), {}
    for p in spec.get("params", []):
        title, n = p["name"], 2
        while title in names:
            title, n = f"{p['name']} {n}", n + 1
        names.add(title)
        low, high = p["min"], p["max"]
        entry = {"id": p["index"], "name": title, "min": low, "max": high,
                 "default": min(max(p["default"], low), high)}
        if p.get("step", 0) >= 1 and whole(p["step"], low, high):
            entry["steps"] = True
        params.append(entry)
        by_index[str(p["index"])] = entry

    presets, taken = [], set()
    for preset in spec.get("presets", []):
        title = re.sub(r'[/\\:*?"<>|\x00-\x1f]+', "-", str(preset.get("name", ""))).strip(" .")[:60]
        if not title or title in taken:
            continue
        taken.add(title)
        values = {}
        for index, value in preset.get("values", {}).items():
            p = by_index.get(str(index))
            if p:
                values[p["name"]] = min(max(value, p["min"]), p["max"])
        presets.append({"name": title, "values": values})

    instrument = bool(spec.get("isInstrument"))
    inputs = [] if instrument else [{"name": "Input", "channels": 2}]
    if not instrument and "getSidechainPtr" in exports:
        inputs.append({"name": "Sidechain", "channels": 2})
    return {
        "name": name, "id": plugin_id, "file": file, "au_code": au_code,
        "type": "instrument" if instrument else "effect",
        "language": "assemblyscript", "source": "plugin.ts",
        "inputs": inputs,
        "outputs": [{"name": "Output", "channels": 2}],
        "midi_in": instrument or bool({"noteOn", "controlChange"} & exports),
        "window": [900, 640],
        "params": params,
        "presets": presets,
    }


def adapter(exports, instrument, sidechain, tempo_slot):
    """plugin.ts: only what this module has."""
    lines = [
        "// Made by `hafen import`: Klanghafen's contract (core/hafen_dsp.h) around a VibePlugin module.",
        "// The sound is in vibe.ts.",
        'import * as vibe from "./vibe";',
        "",
        f"const STRIDE: usize = {STRIDE * 4}; // bytes from one channel to the next",
    ]
    notes = {"noteOn", "noteOff"} <= exports
    if notes:
        lines += ["const down = new StaticArray<u8>(128); // 1: the key is down, 2: only the pedal holds it",
                  "let pedal = false;",
                  "",
                  "function release(key: i32): void {",
                  "  down[key] = 0;",
                  "  vibe.noteOff(key);",
                  "}",
                  "function releaseAll(): void {",
                  "  pedal = false;",
                  "  for (let key = 0; key < 128; key++) if (down[key]) release(key);",
                  "}"]
    lines += ["",
              "export function hafen_prepare(rate: f32): void {",
              *(["  pedal = false;", "  down.fill(0);"] if notes else []),
              f"  vibe.init(rate, {STRIDE}, 2);",
              "}"]
    if not instrument:
        source = "(bus == 0 ? vibe.getInputPtr() : vibe.getSidechainPtr())" if sidechain else "vibe.getInputPtr()"
        lines += ["export function hafen_input(bus: i32, channel: i32): usize {",
                  f"  return {source} + <usize>channel * STRIDE;",
                  "}"]
    lines += ["export function hafen_output(bus: i32, channel: i32): usize {",
              "  return vibe.getOutputPtr() + <usize>channel * STRIDE;",
              "}",
              "export function hafen_set_param(id: i32, value: f32): void {",
              "  store<f32>(vibe.getParamsPtr() + (<usize>id << 2), value);",
              "}",
              "export function hafen_process(frames: i32): void {",
              "  vibe.process(frames);",
              "}"]
    if notes:
        lines += ["",
                  "export function hafen_note_on(id: i32, channel: i32, key: i32, velocity: f32): void {",
                  "  if (key < 0 || key > 127) return;",
                  "  if (down[key] == 2) vibe.noteOff(key); // again while the pedal held it",
                  "  down[key] = 1;",
                  "  vibe.noteOn(key, <f32>440 * Mathf.pow(2, <f32>(key - 69) / 12), velocity);",
                  "}",
                  "export function hafen_note_off(id: i32, channel: i32, key: i32, velocity: f32): void {",
                  "  if (key < 0 || key > 127) releaseAll();",
                  "  else if (down[key]) {",
                  "    if (pedal) down[key] = 2;",
                  "    else release(key);",
                  "  }",
                  "}",
                  "export function hafen_reset(): void {",
                  "  releaseAll();",
                  "}"]
    control = "controlChange" in exports
    if notes or control:
        lines += ["",
                  "export function hafen_midi(status: i32, data1: i32, data2: i32): void {",
                  "  const kind = status & 0xf0;",
                  "  if (kind == 0xb0) {"]
        if notes:
            if instrument:
                lines += ["    if (data1 == 64) { // the sustain pedal: VibePlugin's host does this itself",
                          "      pedal = data2 >= 64;",
                          "      if (!pedal)",
                          "        for (let key = 0; key < 128; key++) if (down[key] == 2) release(key);",
                          "      return;",
                          "    }"]
            lines += ["    if (data1 == 120 || data1 == 123) {", "      releaseAll();", "      return;", "    }"]
        if control:
            lines += ["    vibe.controlChange(data1, <f32>data2 / 127);",
                      "  } else if (kind == 0xe0) {",
                      "    vibe.controlChange(128, <f32>(((data2 << 7) | data1) - 8192) / 8192); // pitch bend",
                      "  } else if (kind == 0xd0) {",
                      "    vibe.controlChange(129, <f32>data1 / 127); // pressure"]
        lines += ["  }", "}"]
    if "transport" in exports or tempo_slot:
        lines += ["",
                  "export function hafen_transport(tempo: f64, beats: f64, seconds: f64, playing: i32,",
                  "                                numerator: i32, denominator: i32): void {"]
        if tempo_slot:
            lines.append(f"  store<f32>(vibe.getParamsPtr() + {TEMPO_SLOT * 4}, <f32>tempo);")
        if "transport" in exports:
            lines.append("  vibe.transport(playing, beats, <f32>tempo);")
        lines.append("}")
    if "getDisplayPtr" in exports:
        lines += ["export function hafen_display(): usize {", "  return vibe.getDisplayPtr();", "}"]
    return "\n".join(lines) + "\n"


def convert(plugin, target, name, file, plugin_id, au_code):
    """Writes what load() read as the plugin folder `target`. Returns what does not come over."""
    code = plugin["assembly"]
    exports = set(re.findall(r"^export function (\w+)", code, re.M))
    for needed in ("init", "process", "getOutputPtr", "getParamsPtr"):
        if needed not in exports:
            raise ValueError(f"the code does not export {needed}")

    m = manifest(plugin, exports, name, file, plugin_id, au_code)
    instrument = m["type"] == "instrument"
    tempo_slot = TEMPO_SLOT not in {p["id"] for p in m["params"]}

    page = plugin["html"]
    scripts = '<script src="hafen.js"></script><script src="vstai.js"></script>'
    page, found = re.subn(r"(?i)<head(\s[^>]*)?>", lambda head: head.group(0) + scripts, page, count=1)
    if not found:
        page = re.sub(r"(?i)^(\s*<!doctype[^>]*>)?", lambda start: start.group(0) + scripts, page, count=1)

    (target / "ui").mkdir(parents=True)
    (target / "vibe.ts").write_text(code, encoding="utf-8")
    (target / "plugin.ts").write_text(adapter(exports, instrument, "getSidechainPtr" in exports, tempo_slot),
                                      encoding="utf-8")
    (target / "ui" / "index.html").write_text(page, encoding="utf-8")
    (target / "plugin.json").write_text(json.dumps(m, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    left_out = []
    if exports & {"getSamplePtr", "setSampleInfo"}:
        left_out.append("loading sound files (samples): Klanghafen has none yet")
    return left_out
