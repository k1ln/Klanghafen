#!/usr/bin/env python3
"""Turns a plugin's plugin.json into what the build needs. Run by CMake.

    manifest.py <plugin folder> <header to write> <cmake file to write>
"""
import json
import sys
from pathlib import Path

TYPES = {"effect": "aufx", "instrument": "aumu"}  # an effect with MIDI input becomes "aumf"


def fail(message):
    sys.exit(f"plugin.json: {message}")


def c(text):
    """A C string literal."""
    return json.dumps(str(text), ensure_ascii=False)


def number(value, what):
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        fail(f"{what} must be a number, not {value!r}")
    return float(value)


def preset_values(preset, params):
    """A preset's value for every parameter, in their order: its own, else the default."""
    values = dict(preset.get("values") or {})
    out = []
    for p in params:
        value = values.pop(p["name"], p["default"])
        what = f'preset "{preset["name"]}": "{p["name"]}"'
        if p.get("labels") and isinstance(value, str):
            if value not in p["labels"]:
                fail(f"{what} must be one of {', '.join(p['labels'])}")
            value = p["labels"].index(value)
        if not p["min"] <= number(value, what) <= p["max"]:
            fail(f"{what} is outside min and max")
        out.append(float(value))
    if values:
        fail(f'preset "{preset["name"]}": no parameter called {", ".join(values)}')
    return out


def load(folder):
    path = folder / "plugin.json"
    try:
        m = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        fail(f"{path}: {error}")
    for key in ("name", "id", "file", "au_code", "type", "language", "source"):
        if not isinstance(m.get(key), str) or not m[key]:
            fail(f'{path}: "{key}" is missing')
    if m["type"] not in TYPES:
        fail(f'"type" must be one of {", ".join(TYPES)}')
    if len(m["au_code"]) != 4 or not m["au_code"].isalnum():
        fail('"au_code" must be four letters or digits')
    if not (folder / m["source"]).is_file():
        fail(f'no source file {folder / m["source"]}')

    for side in ("inputs", "outputs"):
        buses = m.setdefault(side, [])
        if len(buses) > 8:
            fail(f'at most 8 {side}')
        for bus in buses:
            if bus.get("channels") not in range(1, 17) or not bus.get("name"):
                fail(f'each of "{side}" needs a "name" and 1..16 "channels"')
    if not m["outputs"]:
        fail('"outputs" needs at least one bus')
    if m["type"] == "effect" and not m["inputs"]:
        fail('an effect needs "inputs"')

    # "pool": the host sees this many parameters from 0 to 1, and the audio code can be replaced
    # while the plugin runs. "params" are those of the code built in.
    pool = m.setdefault("pool", 0)
    if not isinstance(pool, int) or not 0 <= pool <= 128:
        fail('"pool" must be 1..128')
    if pool and m.get("presets"):
        fail('a plugin with a "pool" has no presets: its parameters come from the loaded code')

    for key, default in (("vendor", "Klanghafen"), ("version", "0.1.0"), ("au_manufacturer", "Klhf"),
                         ("au_manufacturer_name", ""), ("output_name", "")):
        m.setdefault(key, default)
        if not isinstance(m[key], str):
            fail(f'"{key}" must be text')
    m["au_manufacturer_name"] = m["au_manufacturer_name"] or m["vendor"]
    if len(m["au_manufacturer"]) != 4 or not m["au_manufacturer"].isalnum():
        fail('"au_manufacturer" must be four letters or digits')
    more = m.setdefault("ui", [])  # folders whose files join the plugin's ui/, before ui/ of the framework
    if not isinstance(more, list) or not all(isinstance(d, str) and (folder / d).is_dir() for d in more):
        fail('"ui" must be a list of folders that exist')
    if not isinstance(m.setdefault("resizable", False), bool):
        fail('"resizable" must be true or false')
    notices = m.setdefault("notices", [])  # license texts of your own and of what you put in
    if not isinstance(notices, list) or not all((folder / str(x)).is_file() for x in notices):
        fail('"notices" must be a list of files that exist')
    native = m.setdefault("native", [])  # C++ of the plugin's own, see core/host/app.h
    for source in native:
        if not (folder / source).is_file():
            fail(f"no source file {folder / source}")
    if native and not pool:
        fail('"native" needs a "pool"')
    # "juce": this plugin takes the place of one made with JUCE, so that DAW projects find it.
    juce = m.get("juce")
    if juce is not None:
        codes = [juce.get("manufacturer", ""), juce.get("code", "")]
        if not pool or not all(len(c) == 4 and c.isalnum() for c in codes) or not juce.get("param_prefix"):
            fail('"juce" needs a "pool", a four letter "manufacturer" and "code", and a "param_prefix"')
        m["au_manufacturer"], m["au_code"] = codes

    ids = set()
    params = m.setdefault("params", [])
    for p in params:
        if not isinstance(p.get("id"), int) or p["id"] < 0 or p["id"] in ids or not p.get("name"):
            fail('each parameter needs a "name" and its own "id" (0, 1, 2 ...)')
        if pool and p["id"] >= pool:
            fail(f'{p["name"]}: with a "pool" of {pool}, ids go up to {pool - 1}')
        ids.add(p["id"])
        labels = p.get("labels")
        if labels is not None:  # a choice: the value is the label's number
            if not isinstance(labels, list) or len(labels) < 2:
                fail(f'{p["name"]}: "labels" needs at least two entries')
            p["min"], p["max"], p["steps"] = 0, len(labels) - 1, True
            p.setdefault("default", 0)
        low, high, default = (number(p.get(k), f'{p["name"]}: "{k}"') for k in ("min", "max", "default"))
        if not (low < high and low <= default <= high):
            fail(f'{p["name"]}: needs min < max and a default between them')
    names = set()
    for preset in m.setdefault("presets", []):
        name = preset.get("name")
        if (not isinstance(name, str) or not 0 < len(name.encode()) <= 100 or name != name.strip(" .")
                or any(ord(ch) < 32 or ch in '/\\:*?"<>|' for ch in name) or name in names):
            fail(f'each preset needs its own "name", usable as a file name, not {name!r}')
        names.add(name)
        preset_values(preset, params)
    # The default page: up to five knobs a row (a row of buttons takes two places), and keys for
    # an instrument.
    places = sum(2 if len(p.get("labels") or []) > 2 else 1 for p in params)
    size = [460, 100 + 97 * max(1, -(-places // 5)) + (72 if m["type"] == "instrument" else 0)]
    window = m.setdefault("window", size)
    if len(window) != 2 or not all(isinstance(n, int) and 100 <= n <= 4000 for n in window):
        fail('"window" must be [width, height]')
    m.setdefault("midi_in", m["type"] == "instrument")
    m.setdefault("midi_out", False)
    return m


def juce_hash(text):
    """JUCE's String::hashCode, kept positive: the number a DAW knows a JUCE parameter by."""
    value = 0
    for ch in text:
        value = (value * 31 + ord(ch)) & 0xFFFFFFFF
    return value & 0x7FFFFFFF


def juce_component_id(manufacturer, code):
    """The 16 bytes of a JUCE plugin's VST3 class id, in the layout Windows uses: the form the
    wrapper takes on every system."""
    words = [0xABCDEF01, 0x9182FAEB, int.from_bytes(manufacturer.encode(), "big"), int.from_bytes(code.encode(), "big")]
    data = [b for word in words for b in word.to_bytes(4, "big")]
    data[0:8] = [data[3], data[2], data[1], data[0], data[5], data[4], data[7], data[6]]
    return ", ".join(f"0x{b:02X}" for b in data)


def lv2_ports(m):
    """The LV2 ports in the order of their numbers: (kind, symbol, what it belongs to)."""
    ports = [("events", "events", None)]
    if m["midi_out"]:
        ports.append(("events_out", "events_out", None))
    ports += [("param", f"p{p['id']}", p) for p in host_params(m)]
    # After the parameters: some hosts list every control, and these two are not the user's.
    ports += [("latency", "latency", None), ("freewheel", "freewheel", None)]
    for kind, side in (("in", "inputs"), ("out", "outputs")):
        ports += [(kind, f"{kind}{b}_{ch}", (b, ch)) for b, bus in enumerate(m[side]) for ch in range(bus["channels"])]
    return ports


def lv2_header(m):
    """Where each group of LV2 ports starts."""
    kinds = [kind for kind, _, _ in lv2_ports(m)]
    at = lambda kind: kinds.index(kind) if kind in kinds else -1
    numbers = {"events": 0, "eventsOut": at("events_out"), "latency": at("latency"),
               "freewheel": at("freewheel"), "params": at("latency") - len(host_params(m)),
               "inputs": at("freewheel") + 1,
               "outputs": len(kinds) - kinds.count("out"), "count": len(kinds)}
    return [f"inline constexpr int {name} = {value};" for name, value in numbers.items()]


def host_params(m):
    """What the host sees: the plugin's parameters, or those of its pool."""
    if not m["pool"]:
        return m["params"]
    juce = m.get("juce")
    return [{"id": juce_hash(f"{juce['param_prefix']}{i}") if juce else i, "name": f"Param {i + 1}",
             "min": 0, "max": 1, "default": 0} for i in range(m["pool"])]


def header(m):
    lines = [
        "// Generated from plugin.json by tools/manifest.py.",
        "#pragma once",
        "#include <array>",
        "#include <cstdint>",
        "",
        "namespace hafen::manifest {",
        "",
        f"inline constexpr const char* id = {c(m['id'])};",
        f"inline constexpr const char* name = {c(m['name'])};",
    ]
    for key, value in (("instrument", m["type"] == "instrument"), ("midiIn", m["midi_in"]),
                       ("midiOut", m["midi_out"])):
        lines.append(f"inline constexpr bool {key} = {'true' if value else 'false'};")
    lines.append(f"inline constexpr int windowWidth = {m['window'][0]}, windowHeight = {m['window'][1]};")
    lines.append(f"inline constexpr const char* vendor = {c(m['vendor'])};")
    lines.append(f"inline constexpr bool resizable = {'true' if m['resizable'] else 'false'};")
    lines.append(f"inline constexpr const char* version = {c(m['version'])};")
    juce = m.get("juce")
    lines.append(f"inline constexpr bool hasComponentId = {'true' if juce else 'false'};")
    data = juce_component_id(juce["manufacturer"], juce["code"]) if juce else "0"
    lines.append(f"inline constexpr unsigned char componentId[16] = {{ {data} }};")

    lines += ["", "struct Bus { const char* name; int channels; };"]
    for side in ("inputs", "outputs"):
        entries = "".join(f"\n    Bus {{ {c(b['name'])}, {b['channels']} }}," for b in m[side])
        lines.append(f"inline constexpr std::array<Bus, {len(m[side])}> {side} {{{{{entries} }}}};")

    lines.append(f"inline constexpr int pool = {m['pool']};")
    params_of_host = host_params(m)
    # The built-in code's parameters, as core/host/pool.h describes them.
    text = "".join(
        "\t".join([str(p["id"]), repr(float(p["min"])), repr(float(p["max"])), repr(float(p["default"])),
                   "1" if p.get("steps") else "0", p["name"], p.get("unit", ""), "|".join(p.get("labels") or [])]) + "\n"
        for p in m["params"]) if m["pool"] else ""
    lines.append(f'inline constexpr const char* builtin = R"hafen({text})hafen";')

    lines += ["", "struct Param {", "    std::uint32_t id;", "    const char* name;",
              "    double min, max, def;", "    const char* unit;", "    bool stepped;",
              "    const char* const* labels; // nullptr unless the parameter is a choice", "};"]
    entries = []
    for p in params_of_host:
        labels = "nullptr"
        if p.get("labels"):
            labels = f"labels{p['id']}"
            lines.append(f"inline constexpr const char* {labels}[] = {{ {', '.join(map(c, p['labels']))} }};")
        entries.append(f"\n    Param {{ {p['id']}, {c(p['name'])}, {float(p['min'])!r}, {float(p['max'])!r}, "
                       f"{float(p['default'])!r}, {c(p.get('unit', ''))}, "
                       f"{'true' if p.get('steps') else 'false'}, {labels} }},")
    lines.append(f"inline constexpr std::array<Param, {len(entries)}> params {{{{{''.join(entries)} }}}};")

    lines += ["", f"struct Preset {{ const char* name; std::array<float, {len(m['params'])}> values; }};"]
    entries = []
    for preset in m["presets"]:
        values = ", ".join(f"{v!r}f" for v in preset_values(preset, m["params"]))
        entries.append(f"\n    Preset {{ {c(preset['name'])}, {{{{ {values} }}}} }},")
    body = f" {{{{{''.join(entries)} }}}}" if entries else " {}"
    lines.append(f"inline constexpr std::array<Preset, {len(entries)}> presets{body};")

    # For the plugin's page: hafen.info() returns this.
    described = json.dumps({"name": m["name"], "instrument": m["type"] == "instrument", "params": m["params"]},
                           ensure_ascii=False)
    lines += ["", f'inline constexpr const char* paramsJson = R"hafen({described})hafen";',
              "", "namespace lv2 {", *lv2_header(m), "} // namespace lv2",
              "", "} // namespace hafen::manifest", ""]
    return "\n".join(lines)


def cmake(m):
    au_type = "aumf" if m["type"] == "effect" and m["midi_in"] else TYPES[m["type"]]
    values = {
        "ID": m["id"], "NAME": m["name"], "FILE": m["file"], "AU_CODE": m["au_code"], "AU_TYPE": au_type,
        "TYPE": m["type"], "LANGUAGE": m["language"], "SOURCE": m["source"],
        "POOL": m["pool"], "IN_CHANNELS": ",".join(str(b["channels"]) for b in m["inputs"]) or "0",
        "OUT_CHANNELS": ",".join(str(b["channels"]) for b in m["outputs"]),
        "VERSION": m["version"], "AU_MANUFACTURER": m["au_manufacturer"],
        "AU_MANUFACTURER_NAME": m["au_manufacturer_name"], "OUTPUT_NAME": m["output_name"],
        "NATIVE": ";".join(m["native"]), "JUCE": 1 if m.get("juce") else 0, "UI": ";".join(m["ui"]),
        "NOTICES": ";".join(m["notices"]),
    }
    return "".join(f"set(PLUGIN_{key} [==[{value}]==])\n" for key, value in values.items())


def write(path, text):
    """Only if it changed, so nothing is rebuilt for no reason."""
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text(encoding="utf-8") != text:
        path.write_text(text, encoding="utf-8")


if __name__ == "__main__":
    folder, header_file, cmake_file = sys.argv[1:]
    manifest = load(Path(folder))
    write(header_file, header(manifest))
    write(cmake_file, cmake(manifest))
    write(Path(header_file).with_name("manifest.json"), json.dumps(manifest))  # for the tests
