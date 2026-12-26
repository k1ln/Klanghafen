#!/usr/bin/env python3
"""Writes the description files of an LV2 plugin from plugin.json. Run by CMake.

    lv2.py <plugin folder> <bundle folder> <plugin binary> <window binary> <CocoaUI|X11UI|WindowsUI>
"""
import json
import sys
import tempfile
from pathlib import Path

import manifest

PREFIXES = """\
@prefix atom: <http://lv2plug.in/ns/ext/atom#> .
@prefix doap: <http://usefulinc.com/ns/doap#> .
@prefix foaf: <http://xmlns.com/foaf/0.1/> .
@prefix lv2: <http://lv2plug.in/ns/lv2core#> .
@prefix midi: <http://lv2plug.in/ns/ext/midi#> .
@prefix opts: <http://lv2plug.in/ns/ext/options#> .
@prefix pg: <http://lv2plug.in/ns/ext/port-groups#> .
@prefix pprops: <http://lv2plug.in/ns/ext/port-props#> .
@prefix pset: <http://lv2plug.in/ns/ext/presets#> .
@prefix rdfs: <http://www.w3.org/2000/01/rdf-schema#> .
@prefix rsz: <http://lv2plug.in/ns/ext/resize-port#> .
@prefix time: <http://lv2plug.in/ns/ext/time#> .
@prefix ui: <http://lv2plug.in/ns/extensions/ui#> .
@prefix units: <http://lv2plug.in/ns/extensions/units#> .
@prefix urid: <http://lv2plug.in/ns/ext/urid#> .
"""

UNITS = {"dB": "db", "ms": "ms", "s": "s", "Hz": "hz", "kHz": "khz", "%": "pc", "st": "semitone12TET"}

# Channel count -> port group class and the role of each channel, in the order of the DSP.
GROUPS = {1: ("MonoGroup", ["center"]), 2: ("StereoGroup", ["left", "right"]),
          6: ("FivePointOneGroup", ["left", "right", "center", "lowFrequencyEffects", "rearLeft", "rearRight"]),
          8: ("SevenPointOneGroup", ["left", "right", "center", "lowFrequencyEffects", "rearLeft", "rearRight",
                                     "sideLeft", "sideRight"])}


def text(value):
    """A Turtle string."""
    return json.dumps(str(value), ensure_ascii=False)


def number(value):
    """A number, or a place in a template ("@...@") that an export fills in."""
    return value if isinstance(value, str) else repr(float(value))


def block(subject, properties):
    return subject + "\n    " + " ;\n    ".join(properties) + " .\n"


def port(m, uri, index, kind, symbol, what):
    """The properties of one port."""
    head = [f"lv2:index {index}", f"lv2:symbol {text(symbol)}"]
    direction = "lv2:OutputPort" if kind in ("events_out", "latency", "out") else "lv2:InputPort"

    if kind in ("events", "events_out"):
        out = [f"a {direction}, atom:AtomPort", *head, "atom:bufferType atom:Sequence",
               "rsz:minimumSize 16384", f'lv2:name {text("MIDI out" if kind == "events_out" else "Events")}']
        if kind == "events_out":
            return out + ["atom:supports midi:MidiEvent"]
        supports = "midi:MidiEvent, time:Position" if m["midi_in"] else "time:Position"
        return out + [f"atom:supports {supports}", "lv2:designation lv2:control"]

    if kind == "latency":
        return [f"a {direction}, lv2:ControlPort", *head, 'lv2:name "Latency"', "lv2:designation lv2:latency",
                "lv2:portProperty lv2:reportsLatency, lv2:integer, lv2:connectionOptional, pprops:notOnGUI",
                "lv2:minimum 0", "lv2:maximum 384000"]
    if kind == "freewheel":
        return [f"a {direction}, lv2:ControlPort", *head, 'lv2:name "Freewheel"',
                "lv2:designation lv2:freeWheeling",
                "lv2:portProperty lv2:toggled, lv2:connectionOptional, pprops:notOnGUI",
                "lv2:default 0", "lv2:minimum 0", "lv2:maximum 1"]

    if kind == "param":
        p = what
        name = p["name"] if p["name"].startswith("@") else text(p["name"])
        out = [f"a {direction}, lv2:ControlPort", *head, f'lv2:name {name}',
               f'lv2:default {number(p["default"])}', f'lv2:minimum {number(p["min"])}',
               f'lv2:maximum {number(p["max"])}']
        if p.get("steps"):
            out.append("lv2:portProperty lv2:integer")
        if p.get("labels"):
            out.append("lv2:portProperty lv2:enumeration")
            out.append("lv2:scalePoint " + " , ".join(
                f"[ rdfs:label {text(label)} ; rdf:value {number(p['min'] + n)} ]"
                for n, label in enumerate(p["labels"])))
        unit = p.get("unit")
        if unit in UNITS:
            out.append(f"units:unit units:{UNITS[unit]}")
        elif unit:
            render = "%f " + unit.replace("%", "%%")
            out.append(f"units:unit [ a units:Unit ; rdfs:label {text(unit)} ; units:symbol {text(unit)} ; "
                       f"units:render {text(render)} ]")
        return out

    bus_index, channel = what
    bus = m["inputs" if kind == "in" else "outputs"][bus_index]
    group = GROUPS.get(bus["channels"])
    name = bus["name"] if bus["channels"] == 1 else f'{bus["name"]} {channel + 1}'
    out = [f"a {direction}, lv2:AudioPort", *head, f"lv2:name {text(name)}",
           f"pg:group <{uri}#{kind}{bus_index}>"]
    if group:
        out.append(f"lv2:designation pg:{group[1][channel]}")
    if kind == "in" and bus_index > 0:  # a sidechain may be left unconnected
        out.append("lv2:portProperty lv2:isSideChain, lv2:connectionOptional")
    return out


def write_bundle(m, bundle, binary, window, window_class):
    uri = "urn:klanghafen:" + m["id"]
    presets = [(f"{uri}#preset{n}", preset) for n, preset in enumerate(m["presets"])]
    version = "lv2:minorVersion 2 ;\n    lv2:microVersion 0"

    listing = [PREFIXES,
               block(f"<{uri}>", ["a lv2:Plugin", f"lv2:binary <{binary}>", f"rdfs:seeAlso <{m['file']}.ttl>"]),
               block(f"<{uri}#ui>", [f"a ui:{window_class}", f"ui:binary <{window}>",
                                     f"rdfs:seeAlso <{m['file']}.ttl>"])]
    listing += [block(f"<{preset_uri}>", ["a pset:Preset", f"lv2:appliesTo <{uri}>",
                                          f"rdfs:label {text(preset['name'])}", "rdfs:seeAlso <presets.ttl>"])
                for preset_uri, preset in presets]

    ports = ["[\n        " + " ;\n        ".join(port(m, uri, n, *entry)) + "\n    ]"
             for n, entry in enumerate(manifest.lv2_ports(m))]
    kind = "lv2:InstrumentPlugin, lv2:Plugin" if m["type"] == "instrument" else "lv2:Plugin"
    description = [
        f"a {kind}", f"doap:name {text(m['name'])}",
        # The author belongs to a project: a checker refuses doap:maintainer on the plugin itself.
        'lv2:project [ a doap:Project ; doap:name "Klanghafen" ; '
        'doap:maintainer [ a foaf:Organization ; foaf:name "Klanghafen" ] ]',
        version, "lv2:requiredFeature urid:map", f"ui:ui <{uri}#ui>",
        "lv2:port " + " , ".join(ports)]
    groups = []
    for side, kind_of, group_class in (("inputs", "in", "InputGroup"), ("outputs", "out", "OutputGroup")):
        for n, bus in enumerate(m[side]):
            classes = [f"pg:{group_class}"] + ([f"pg:{GROUPS[bus['channels']][0]}"] if bus["channels"] in GROUPS else [])
            properties = ["a " + ", ".join(classes), f'lv2:symbol "{kind_of}{n}"', f"lv2:name {text(bus['name'])}"]
            if kind_of == "in" and n > 0:
                properties.append(f"pg:sideChainOf <{uri}#in0>")
            groups.append(block(f"<{uri}#{kind_of}{n}>", properties))

    window_properties = [
        f"a ui:{window_class}", "lv2:requiredFeature urid:map",
        "lv2:optionalFeature ui:parent, ui:resize, ui:touch, ui:idleInterface, ui:noUserResize, opts:options",
        "lv2:extensionData ui:idleInterface"]

    rdf = "@prefix rdf: <http://www.w3.org/1999/02/22-rdf-syntax-ns#> .\n"
    bundle.mkdir(parents=True, exist_ok=True)
    manifest.write(bundle / "manifest.ttl", "\n".join(listing))
    manifest.write(bundle / f"{m['file']}.ttl", "\n".join(
        [PREFIXES + rdf, block(f"<{uri}>", description), block(f"<{uri}#ui>", window_properties), *groups]))
    if presets:
        symbols = [f"p{p['id']}" for p in m["params"]]
        bodies = []
        for preset_uri, preset in presets:
            values = " , ".join(f'[ lv2:symbol "{symbol}" ; pset:value {number(value)} ]' for symbol, value
                                in zip(symbols, manifest.preset_values(preset, m["params"])))
            properties = ["a pset:Preset", f"lv2:appliesTo <{uri}>", f"rdfs:label {text(preset['name'])}"]
            bodies.append(block(f"<{preset_uri}>", properties + ([f"lv2:port {values}"] if values else [])))
        manifest.write(bundle / "presets.ttl", "\n".join([PREFIXES, *bodies]))


def write_template(m, header, window_class):
    """The description of a plugin with a pool as C++ text, for core/host/product.cpp: an exported
    copy is an LV2 plugin of its own, with its own id, name and knobs. It fills in @ID@, @NAME@,
    @BINARY@, and for each knob n @Nn@ (its name) and @Dn@ (where it stands)."""
    params = [{**p, "name": f"@N{n}@", "default": f"@D{n}@"} for n, p in enumerate(manifest.host_params(m))]
    given = {**m, "id": "@ID@", "name": "@NAME@", "file": "plugin", "presets": [], "params": params, "pool": 0}
    with tempfile.TemporaryDirectory() as folder:
        write_bundle(given, Path(folder), "@BINARY@", "@BINARY@", window_class)
        files = {name: (Path(folder) / name).read_text(encoding="utf-8") for name in ("manifest.ttl", "plugin.ttl")}
    files["plugin.ttl"] = files["plugin.ttl"].replace('"@NAME@"', "@NAME@")
    # In parts: a compiler takes only so long a text in one piece.
    lines = ["// Generated by tools/lv2.py --template.", "#pragma once", "namespace hafen::lv2template {"]
    for name, content in files.items():
        parts = [content[at:at + 8000] for at in range(0, len(content), 8000)]
        lines.append(f"static const char* const {name.split('.')[0]}[] = {{")
        lines += [f'R"ttl({part})ttl",' for part in parts]
        lines.append("};")
    lines.append("} // namespace hafen::lv2template")
    manifest.write(header, "\n".join(lines) + "\n")


if __name__ == "__main__":
    if sys.argv[1] == "--template":
        folder, header, window_class = sys.argv[2:]
        write_template(manifest.load(Path(folder)), Path(header), window_class)
        sys.exit()
    folder, bundle, binary, window, window_class = sys.argv[1:]
    write_bundle(manifest.load(Path(folder)), Path(bundle), binary, window, window_class)
