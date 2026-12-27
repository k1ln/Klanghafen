#!/usr/bin/env python3
"""Builds the website in docs/ (GitHub Pages) from web/site/.

    python3 tools/site.py              pages, and the plugins that play in them
    python3 tools/site.py --pages      only the pages (no compilers needed)

The code shown in the tutorials is read from web/site/tutorial/, and those folders are built and
played with "hafen check" before their .wasm goes into the site: what a page shows is what runs.
Screenshots are taken by web/site/shots.mjs.
"""
import html
import json
import math
import random
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "web" / "site"
OUT = ROOT / "docs"
REPO = "https://github.com/k1ln/Klanghafen"
sys.path.insert(0, str(ROOT / "tools"))
import manifest  # noqa: E402

DEMOS = ["tide", "lantern", "harbour"]
PAGES = [  # file, title, the entry in the navigation
    ("index", "Klanghafen: write the sound once, get every plugin", None),
    ("start", "Get started", "Get started"),
    ("tutorials", "Tutorials", "Tutorials"),
    ("tutorial-tremolo", "Your first effect", "Tutorials"),
    ("tutorial-synth", "Build a synth", "Tutorials"),
    ("tutorial-reverb", "A reverb with its own window", "Tutorials"),
    ("reference", "Reference", "Reference"),
]
NAV = [("start", "Get started"), ("tutorials", "Tutorials"), ("reference", "Reference"), ("index#play", "Play")]

LOGO = ('<svg viewBox="0 0 32 32" aria-hidden="true"><circle cx="16" cy="16" r="15" fill="#10213b"/>'
        '<path d="M13 9h6l1.6 14h-9.2z" fill="#e9f0fc"/><rect x="13.5" y="6" width="5" height="4" rx="1" fill="#ffb454"/>'
        '<path d="M12 15h8" stroke="#ff7d6b" stroke-width="2.4"/>'
        '<path d="M3 24c3-3 6-3 9 0s6 3 9 0 6-3 8 0" fill="none" stroke="#4cc9f0" stroke-width="2.2" stroke-linecap="round"/></svg>')


# ---- code -----------------------------------------------------------------------------------------

KEYWORDS = set("""as auto bool break case class const constexpr continue default defer do double else
enum export extern false float fn for foreach func if impl import in inline int let loop match mod mut
namespace nil null package proc pub public private return self short sizeof static struct switch template
this true type typedef union unsafe usize unsigned use using var void while with f32 i32 u8 v128 float32
cdecl elif discard import_module then end local process when unless""".split())


def highlight(code, language):
    """Comments, strings, numbers, keywords and calls: enough to read code by."""
    if language in ("text", ""):
        return html.escape(code)
    comment = {"python": r"#[^\n]*", "sh": r"(?<![\w$])#[^\n]*", "nim": r"#[^\n]*",
               "html": r"<!--.*?-->", "json": r"(?!x)x"}.get(language, r"//[^\n]*|/\*.*?\*/")
    pattern = re.compile(
        rf"(?P<c>{comment})|(?P<s>\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n]){{0,2}}')"
        r"|(?P<n>\b\d[\d_]*(?:\.\d+)?f?\b)|(?P<w>[A-Za-z_]\w*)", re.S)
    out, at = [], 0
    for match in pattern.finditer(code):
        out.append(html.escape(code[at:match.start()]))
        kind, text = match.lastgroup, match.group()
        if kind == "w":
            kind = "k" if text in KEYWORDS else "f" if code[match.end():match.end() + 1] == "(" else None
        if kind == "w" or (language in ("html", "sh") and kind in ("k", "f", "n")):
            kind = None
        out.append(f'<span class="{kind}">{html.escape(text)}</span>' if kind else html.escape(text))
        at = match.end()
    out.append(html.escape(code[at:]))
    return "".join(out)


def language_of(path):
    return {".c": "c", ".h": "c", ".cpp": "cpp", ".rs": "rust", ".zig": "zig", ".go": "go", ".nim": "nim",
            ".d": "d", ".ts": "ts", ".dsp": "faust", ".json": "json", ".html": "html", ".py": "python",
            ".toml": "text"}.get(Path(path).suffix, "text")


def block(code, language, name="", classes="", copy=True):
    button = '<button class="copy" type="button">Copy</button>' if copy else ""
    return (f'<div class="code {classes}"><div class="name"><span>{html.escape(name)}</span>{button}</div>'
            f'<pre><code>{highlight(code.rstrip(), language)}</code></pre></div>')


def terminal(text):
    lines = []
    for line in text.strip("\n").split("\n"):
        if line.startswith("$ "):
            command, _, note = line[2:].partition("   #")
            lines.append(f'<span class="prompt">$</span> {html.escape(command)}'
                         + (f'<span class="c">   #{html.escape(note)}</span>' if note else ""))
        else:
            lines.append(html.escape(line))
    commands = "\n".join(l[2:].partition("   #")[0].rstrip() for l in text.strip("\n").split("\n") if l.startswith("$ "))
    return ('<div class="code term"><div class="name"><span>terminal</span>'
            '<button class="copy" type="button">Copy</button></div>'
            f'<pre><code data-copy="{html.escape(commands)}">{chr(10).join(lines)}</code></pre></div>')


def languages():
    """The gain starter in all nine languages, behind tabs."""
    found = [("C", "c", "gain.c"), ("C++", "cpp", "gain.cpp"), ("Rust", "rust", "src/lib.rs"),
             ("Zig", "zig", "gain.zig"), ("AssemblyScript", "assemblyscript", "gain.ts"),
             ("Go", "go", "gain.go"), ("Nim", "nim", "gain.nim"), ("D", "d", "gain.d"), ("Faust", "faust", "gain.dsp")]
    tabs, panels = [], []
    for i, (title, folder, name) in enumerate(found):
        path = ROOT / "languages" / folder / "gain" / name
        tabs.append(f'<button type="button" role="tab" aria-selected="{str(i == 0).lower()}">{title}</button>')
        panels.append(f'<div class="panel" role="tabpanel"{"" if i == 0 else " hidden"}>'
                      f'{block(path.read_text(encoding="utf-8"), language_of(name), f"languages/{folder}/gain/{name}")}</div>')
    return f'<div class="tabbed"><div class="tabs" role="tablist">{"".join(tabs)}</div>{"".join(panels)}</div>'


# ---- diagrams -------------------------------------------------------------------------------------

def svg(width, height, body, label):
    arrows = "".join(
        f'<marker id="{name}" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="7" markerHeight="7" orient="auto">'
        f'<path d="M0 0L10 5L0 10z" fill="{color}"/></marker>'
        for name, color in [("a", "#4f6b99"), ("as", "#4cc9f0"), ("al", "#ffb454"), ("at", "#6ee7d8")])
    return (f'<div class="diagram"><svg viewBox="0 0 {width} {height}" role="img" aria-label="{html.escape(label)}">'
            f'<defs>{arrows}</defs>{body}</svg></div>')


def box(x, y, w, h, title, sub="", kind="", rx=10):
    middle = x + w / 2
    text = (f'<text x="{middle}" y="{y + h / 2 + 5}" text-anchor="middle">{html.escape(title)}</text>' if not sub else
            f'<text x="{middle}" y="{y + h / 2 - 3}" text-anchor="middle">{html.escape(title)}</text>'
            f'<text class="sub" x="{middle}" y="{y + h / 2 + 15}" text-anchor="middle">{html.escape(sub)}</text>')
    return f'<rect class="box {kind}" x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}"/>{text}'


def wire(path, kind="", arrow=True):
    marker = {"": "a", "flow": "as", "flow lamp": "al", "flow teal": "at"}[kind]
    head = f' marker-end="url(#{marker})"' if arrow else ""
    return f'<path class="{kind or "wire"}" d="{path}"{head}/>'


def text(x, y, words, kind="", anchor="middle"):
    return f'<text class="{kind}" x="{x}" y="{y}" text-anchor="{anchor}">{html.escape(words)}</text>'


def fig_pipeline():
    body = []
    names = ["C", "C++", "Rust", "Zig", "AssemblyScript", "Go", "Nim", "D", "Faust"]
    for i, name in enumerate(names):
        y = 14 + i * 38
        body.append(box(10, y, 150, 30, name, rx=15))
        body.append(wire(f"M160 {y + 15} C 230 {y + 15}, 230 181, 300 181", "flow", arrow=False))
    body.append(box(300, 150, 130, 62, "one .wasm", "imports nothing", "sea"))
    body.append(box(300, 280, 130, 56, "your window", "plain HTML", "lamp"))
    body.append(wire("M430 181 L 516 181", "flow"))
    body.append(wire("M430 308 C 480 308, 470 210, 518 200", "flow lamp"))
    body.append('<circle cx="580" cy="181" r="60" class="box teal"/>')
    body.append(text(580, 177, "Klanghafen"))
    body.append(text(580, 196, "⚓", "sub"))
    formats = [("CLAP", "the core"), ("VST3", ""), ("Audio Unit", "macOS"), ("LV2", ""),
               ("Standalone", "an app"), ("WebCLAP", "in a web page"), ("AAX", "untested")]
    for i, (name, sub) in enumerate(formats):
        y = 8 + i * 50
        body.append(wire(f"M640 181 C 720 181, 700 {y + 21}, 786 {y + 21}", "flow teal"))
        body.append(box(790, y, 180, 42, name, sub))
    return svg(980, 362, "".join(body),
               "Audio code in nine languages becomes one wasm module; with an HTML window, Klanghafen makes "
               "CLAP, VST3, Audio Unit, LV2, standalone, WebCLAP and AAX plugins of it.")


def fig_inside():
    body = [f'<rect class="group" x="10" y="14" width="960" height="330" rx="16"/>', text(30, 40, "your DAW", "sub", "start"),
            f'<rect class="group" x="180" y="56" width="770" height="270" rx="14"/>', text(200, 82, "the plugin", "sub", "start")]
    body.append(box(30, 110, 120, 70, "audio tracks", "and MIDI"))
    body.append(box(30, 230, 120, 70, "automation", "and project"))
    body.append(box(230, 110, 220, 190, "host code", "C++, core/host", "teal"))
    body.append(box(540, 100, 380, 90, "your sound: dsp.wasm", "runs in Wasmtime, on the audio thread", "sea"))
    body.append(box(540, 230, 380, 70, "your window: HTML", "the system's WebView, on the main thread", "lamp"))
    body.append(wire("M150 145 L 228 145", "flow"))
    body.append(wire("M150 265 L 228 265", "flow teal"))
    body.append(wire("M450 134 L 538 134", "flow"))
    body.append(wire("M538 160 L 452 160", "flow"))
    body.append(text(495, 122, "audio in", "sub"))
    body.append(text(495, 180, "audio out", "sub"))
    body.append(wire("M450 252 L 538 252", "flow lamp"))
    body.append(wire("M538 278 L 452 278", "flow lamp"))
    body.append(text(495, 240, "values", "sub"))
    body.append(text(495, 298, "set, notes", "sub"))
    return svg(980, 358, "".join(body),
               "Inside a plugin: the host code passes audio to your wasm module in Wasmtime and talks to "
               "your HTML window in the system WebView.")


def fig_lifecycle():
    body = []
    steps = [("prepare", "sample rate", "sea"), ("set_param", "every one", "lamp"), ("process", "256 frames", "teal"),
             ("process", "100 frames", "teal"), ("note_on", "key 60", "lamp"), ("process", "156 frames", "teal")]
    x = 10
    for i, (name, sub, kind) in enumerate(steps):
        body.append(box(x, 40, 140, 64, "hafen_" + name, sub, kind))
        if i < len(steps) - 1:
            body.append(wire(f"M{x + 140} 72 L {x + 162} 72"))
        x += 165
    body.append('<path class="wire" d="M505 126 v10 h470 v-10"/>')
    body.append(text(740, 160, "one block of 256 from the DAW, split where the note falls", "sub"))
    body.append(text(155, 24, "once, then again after a change of sample rate", "sub"))
    return svg(1000, 176, "".join(body),
               "The host calls prepare, sends every parameter, then calls process. A block is split so "
               "that notes and parameter changes fall exactly between two calls.")


def fig_reload():
    body = []
    body.append(box(20, 60, 180, 70, "you save", "in any editor", "lamp"))
    body.append(box(280, 60, 180, 70, "wasm is built", "about a second", "sea"))
    body.append(box(540, 60, 180, 70, "code is swapped", "the plugin keeps running", "teal"))
    body.append(box(800, 60, 180, 70, "you hear it", "in the DAW and browser"))
    for x in (200, 460, 720):
        body.append(wire(f"M{x} 95 L {x + 78} 95", "flow"))
    body.append(wire("M890 130 C 890 196, 110 196, 110 134", "flow teal"))
    body.append(text(500, 200, "a build error? the previous version keeps playing", "sub"))
    return svg(1000, 214, "".join(body), "Hot reload: save, build, swap, hear, and again.")


def wave(x0, width, y, amplitude, function, steps=600):
    points = " ".join(f"{x0 + width * i / steps:.1f},{y - amplitude * function(i / steps):.1f}" for i in range(steps + 1))
    return points


def fig_tremolo():
    tone = lambda t: math.sin(2 * math.pi * 34 * t)
    lfo = lambda t: 1 - 0.8 * 0.5 * (1 - math.sin(2 * math.pi * 2.5 * t))
    rows = [("what goes in", tone, "#8fb4ff", 62), ("the gain: 1 − depth × (1 − wave) / 2", lfo, "#ffb454", 178),
            ("what comes out", lambda t: tone(t) * lfo(t), "#4cc9f0", 296)]
    body = []
    for name, function, color, y in rows:
        body.append(text(20, y - 44, name, "sub", "start"))
        body.append(f'<line class="wire" x1="20" x2="980" y1="{y}" y2="{y}" style="stroke-width:.6;opacity:.5"/>')
        body.append(f'<polyline fill="none" stroke="{color}" stroke-width="1.8" points="{wave(20, 960, y, 36, function)}"/>')
    return svg(1000, 344, "".join(body), "A tone multiplied by a slow wave gives a tone whose loudness rises and falls.")


def fig_adsr():
    body = [f'<line class="wire" x1="40" x2="970" y1="200" y2="200"/>']
    body.append('<path fill="rgba(76,201,240,.14)" stroke="#4cc9f0" stroke-width="2.5" '
                'd="M60 200 L 180 40 C 230 100, 270 110, 340 110 L 640 110 C 690 170, 760 195, 880 200 Z"/>')
    for x, words in [(120, "Attack"), (260, "Decay"), (490, "Sustain"), (760, "Release")]:
        body.append(text(x, 225, words))
    for x, words in [(60, "key down"), (640, "key up")]:
        body.append(f'<line x1="{x}" x2="{x}" y1="24" y2="200" stroke="#ffb454" stroke-dasharray="4 5"/>')
        body.append(text(x, 18, words, "sub"))
    return svg(1000, 240, "".join(body), "An envelope: attack, decay, sustain while the key is held, then release.")


def fig_voice():
    body = [f'<rect class="group" x="10" y="14" width="660" height="232" rx="14"/>', text(30, 40, "one voice, eight of them", "sub", "start")]
    body.append(box(30, 62, 130, 56, "saw", "the note"))
    body.append(box(30, 140, 130, 56, "square", "an octave below"))
    body.append(box(220, 100, 80, 58, "mix", "60 / 40"))
    body.append(box(350, 100, 130, 58, "ladder filter", "24 dB", "sea"))
    body.append(box(530, 100, 110, 58, "× loudness", ""))
    body.append(box(350, 188, 290, 44, "envelope: moves cutoff and loudness", "", "lamp"))
    body.append(wire("M160 90 C 195 90, 190 118, 218 118", "flow"))
    body.append(wire("M160 168 C 195 168, 190 140, 218 140", "flow"))
    body.append(wire("M300 129 L 348 129", "flow"))
    body.append(wire("M480 129 L 528 129", "flow"))
    body.append(wire("M415 188 L 415 162", "flow lamp"))
    body.append(wire("M585 188 L 585 162", "flow lamp"))
    body.append(box(720, 100, 110, 58, "sum of", "all voices"))
    body.append(box(870, 100, 110, 58, "chorus", "stereo", "teal"))
    body.append(wire("M640 129 L 718 129", "flow"))
    body.append(wire("M830 129 L 868 129", "flow"))
    return svg(1000, 260, "".join(body), "Synth signal chain: saw and square into a ladder filter and envelope, "
               "eight voices summed into a stereo chorus.")


def fig_fdn():
    body = [box(10, 140, 110, 56, "input"), box(160, 140, 130, 56, "pre-delay", "0 to 200 ms"),
            box(330, 140, 130, 56, "2 allpasses", "smear the click", "lamp")]
    body += [wire("M120 168 L 158 168", "flow"), wire("M290 168 L 328 168", "flow"), wire("M460 168 L 508 168", "flow")]
    body.append(f'<rect class="group" x="510" y="12" width="330" height="336" rx="14"/>')
    lengths = [1423, 1667, 1871, 2053, 2251, 2399, 2617, 2797]
    for i, length in enumerate(lengths):
        y = 28 + i * 34
        w = 110 + (length - 1423) / 1374 * 110
        body.append(f'<rect class="box sea" x="540" y="{y}" width="{w:.0f}" height="24" rx="12"/>')
        body.append(text(552, y + 17, f"line {i + 1}: {length / 48:.0f} ms", "sub", "start"))
    body.append(box(870, 140, 120, 56, "output", "left, right", "teal"))
    body.append(wire("M840 168 L 868 168", "flow teal"))
    body.append(wire("M780 348 C 780 390, 560 390, 560 352", "flow"))
    body.append(text(670, 402, "damp, turn down, mix every line into every line, and round again", "sub"))
    return svg(1000, 414, "".join(body), "Reverb: pre-delay and allpass diffusers into eight delay lines of "
               "different lengths that feed back into each other.")


def fig_lanes():
    body = [text(20, 26, "one after another: eight turns", "sub", "start")]
    for i in range(8):
        body.append(box(20 + i * 100, 40, 90, 40, f"line {i + 1}", ""))
        if i < 7:
            body.append(wire(f"M{110 + i * 100} 60 L {118 + i * 100} 60"))
    body.append(text(20, 124, "four at a time: two turns", "sub", "start"))
    for group in range(2):
        x = 20 + group * 190
        body.append(f'<rect class="box sea" x="{x}" y="138" width="170" height="134" rx="12"/>')
        for lane in range(4):
            body.append(f'<rect x="{x + 12}" y="{150 + lane * 28}" width="146" height="22" rx="6" fill="#1d3a5c"/>')
            body.append(text(x + 85, 166 + lane * 28, f"line {group * 4 + lane + 1}", "sub"))
    body.append(wire("M190 205 L 208 205"))
    body.append(box(470, 160, 500, 90, "one instruction does four sums", "WebAssembly SIMD: v128, four 32-bit floats", "teal"))
    body.append(wire("M382 205 L 468 205", "flow teal"))
    return svg(1000, 290, "".join(body), "Instead of computing eight delay lines one after another, "
               "SIMD computes four at once, twice.")


def chart():
    rows = [("One line after another, no SIMD", 39.3, "39 ns", False), ("The same, SIMD switched on", 31.7, "32 ns", False),
            ("Written four lines at a time", 8.6, "8.6 ns", True)]
    bars = "".join(
        f'<div>{html.escape(name)}</div><div class="track" title="{html.escape(name)}: {value} ns per stereo frame">'
        f'<div class="bar{" hi" if key else ""}" style="--w:{value / 39.3 * 82:.1f}%"></div><span class="val">{label}</span></div>'
        for name, value, label, key in rows)
    table = "".join(f"<tr><td>{html.escape(n)}</td><td>{v}</td></tr>" for n, v, _, _ in rows)
    return ('<div class="chart"><h3>Time to compute one stereo sample of a 16 line reverb</h3>'
            '<div class="muted">Nanoseconds, lower is better. Wasmtime, as in the plugin, on an Apple Silicon Mac.</div>'
            f'<div class="bars">{bars}</div><details><summary>As a table</summary><table><tr><th>Version</th>'
            f'<th>ns per frame</th></tr>{table}</table></details></div>')


def hero():
    """A harbour at night: a lighthouse whose light is sound, and water that is waveforms."""
    random.seed(7)
    stars = "".join(f'<circle class="star" cx="{random.uniform(0, 1440):.0f}" cy="{random.uniform(8, 380):.0f}" '
                    f'r="{random.choice([0.8, 1, 1.3, 1.7])}" fill="#cfe0ff" style="animation-delay:{random.uniform(0, 4):.1f}s"/>'
                    for _ in range(90))

    def water(y, amplitude, cycles, color, seconds, stroke):
        # Periodic over 720, and 2160 wide: moving it by 720 loops without a seam.
        points = [(x, y + amplitude * (math.sin(2 * math.pi * x * cycles / 720)
                                       + 0.45 * math.sin(2 * math.pi * x * (cycles * 3 + 1) / 720)))
                  for x in range(0, 2161, 6)]
        line = " ".join(f"{x},{v:.1f}" for x, v in points)
        return (f'<g class="wave" style="--t:{seconds}s"><polygon points="0,700 {line} 2160,700" fill="{color}"/>'
                f'<polyline points="{line}" fill="none" stroke="{stroke}" stroke-width="2"/></g>')

    rings = "".join(f'<circle class="ring" cx="1180" cy="236" r="110" fill="none" stroke="#ffcf8a" stroke-width="1.5" '
                    f'style="animation-delay:{i * 1.5}s"/>' for i in range(3))
    boats = "".join(
        f'<g transform="translate({x} {y}) scale({s})"><path d="M-34 0h68l-12 14h-44z" fill="#050b15"/>'
        f'<path d="M0 0v-52" stroke="#1d2f4d" stroke-width="2.5"/><path d="M2-50L30-6H2z" fill="#14233d"/>'
        f'<circle cx="0" cy="-54" r="2.6" fill="{light}"/></g>'
        for x, y, s, light in [(210, 498, 1.0, "#6ee7d8"), (330, 520, 0.7, "#ffb454"), (980, 506, 0.55, "#ff7d6b")])
    return f'''<svg class="scene" viewBox="0 0 1440 640" preserveAspectRatio="xMidYMax slice" aria-hidden="true">
<defs>
 <linearGradient id="sky" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#050914"/><stop offset=".62" stop-color="#0d1c37"/><stop offset=".82" stop-color="#1c3357"/></linearGradient>
 <linearGradient id="light" x1="1" y1="0" x2="0" y2="0"><stop offset="0" stop-color="#ffd89a" stop-opacity=".55"/><stop offset="1" stop-color="#ffd89a" stop-opacity="0"/></linearGradient>
 <radialGradient id="lamp"><stop offset="0" stop-color="#fff3d6"/><stop offset=".3" stop-color="#ffc46b" stop-opacity=".8"/><stop offset="1" stop-color="#ffc46b" stop-opacity="0"/></radialGradient>
 <linearGradient id="fade" x1="0" y1="0" x2="0" y2="1"><stop offset=".82" stop-color="#070d18" stop-opacity="0"/><stop offset="1" stop-color="#070d18"/></linearGradient>
</defs>
<rect width="1440" height="640" fill="url(#sky)"/>
{stars}
<circle cx="190" cy="118" r="34" fill="#dfe9ff" opacity=".92"/><circle cx="204" cy="108" r="30" fill="#0a1328"/>
<g class="beam"><polygon points="1180,236 -200,120 -200,300" fill="url(#light)" opacity=".5"/></g>
{rings}
<path d="M0 452 C 140 428, 250 470, 420 452 S 700 430, 860 455 S 1100 440, 1150 432 L 1440 420 L 1440 520 L 0 520 Z" fill="#0b1528"/>
<path d="M1060 500 L1110 432 L1150 420 L1228 424 L1270 452 L1330 500 Z" fill="#070f1f"/>
<path d="M1154 424 L1166 256 L1194 256 L1206 424 Z" fill="#dce6f7"/>
<path d="M1161 326 L1199 326 L1201.5 362 L1158.5 362 Z" fill="#e06a5c"/>
<path d="M1181 256 L1194 256 L1206 424 L1186 424 Z" fill="#0b1528" opacity=".22"/>
<rect x="1158" y="248" width="44" height="9" rx="2" fill="#1b2b47"/>
<rect x="1167" y="224" width="26" height="24" fill="#ffd089"/>
<path d="M1163 226 L1180 208 L1197 226 Z" fill="#1b2b47"/>
<circle cx="1180" cy="236" r="62" fill="url(#lamp)"/>
<rect x="1173" y="392" width="14" height="32" rx="7" fill="#1b2b47"/>
{water(500, 9, 3, "#0d2240", 26, "rgba(110,200,255,.35)")}
{boats}
{water(540, 13, 2, "#0a1a33", 19, "rgba(76,201,240,.55)")}
{water(584, 16, 3, "#081326", 13, "rgba(110,231,216,.45)")}
<rect width="1440" height="640" fill="url(#fade)"/>
</svg>'''


FIGURES = {"pipeline": fig_pipeline, "inside": fig_inside, "lifecycle": fig_lifecycle, "reload": fig_reload,
           "tremolo": fig_tremolo, "adsr": fig_adsr, "voice": fig_voice, "fdn": fig_fdn, "lanes": fig_lanes,
           "chart": chart, "hero": hero, "languages": languages}


# ---- pages ----------------------------------------------------------------------------------------

def expand(body):
    def code(match):
        path, _, name = match.group(1).partition("|")
        name = name or path
        return block((ROOT / path).read_text(encoding="utf-8"), language_of(path), name)

    body = re.sub(r"\{\{code:([^}]+)\}\}", code, body)
    body = re.sub(r"\{\{term\}\}(.*?)\{\{/term\}\}", lambda m: terminal(m.group(1)), body, flags=re.S)
    body = re.sub(r"\{\{block:(\w+):([^}]*)\}\}\n?(.*?)\{\{/block\}\}",
                  lambda m: block(m.group(3), m.group(1), m.group(2)), body, flags=re.S)
    return re.sub(r"\{\{(\w+)\}\}", lambda m: FIGURES[m.group(1)](), body)


def page(slug, title, entry, body):
    links = "".join(
        f'<a href="{target.replace("#", ".html#") if "#" in target else target + ".html"}"'
        f'{" aria-current=page" if name == entry else ""}>{name}</a>' for target, name in NAV)
    description = ("Klanghafen is an open source audio plugin framework: write the sound in C, C++, Rust, Zig and "
                   "more, the window in HTML, and get CLAP, VST3, Audio Unit and LV2 plugins with hot reload.")
    player = '<script src="site/player.js" defer></script>' if "data-demo=" in body else ""
    heading = title if slug == "index" else f"{title} · Klanghafen"
    return f'''<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{html.escape(heading)}</title>
<meta name="description" content="{description}">
<meta property="og:title" content="{html.escape(heading)}">
<meta property="og:description" content="{description}">
<meta property="og:image" content="https://k1ln.github.io/Klanghafen/img/editor.webp">
<link rel="icon" href="data:image/svg+xml,{LOGO.replace('#', '%23').replace('<svg ', "<svg xmlns='http://www.w3.org/2000/svg' ").replace('"', "'")}">
<link rel="stylesheet" href="site/site.css">
</head>
<body>
<header class="nav"><div class="wrap">
<a class="brand" href="index.html">{LOGO}Klanghafen</a>
<nav>{links}<a href="{REPO}">GitHub</a></nav>
</div></header>
<main>
{body}
</main>
<footer><div class="wrap">
<div>Klanghafen is open source under the <a href="{REPO}/blob/main/LICENSE.md">MIT license</a>.<br>
<span class="muted">VST is a registered trademark of Steinberg Media Technologies GmbH. Audio Units is a trademark of
Apple Inc. AAX and Pro Tools are trademarks of Avid Technology, Inc.</span></div>
<div><a href="{REPO}">Source</a><a href="{REPO}/blob/main/docs/guide.md">Guide</a><a href="{REPO}/blob/main/docs/status.md">Status</a></div>
</div></footer>
<script src="site/site.js"></script>
{player}
</body>
</html>
'''


def build_pages():
    (OUT / "site").mkdir(parents=True, exist_ok=True)
    for name in ("site.css", "site.js", "player.js"):
        shutil.copy2(SOURCE / "assets" / name, OUT / "site" / name)
    for slug, title, entry in PAGES:
        body = expand((SOURCE / "pages" / f"{slug}.html").read_text(encoding="utf-8"))
        (OUT / f"{slug}.html").write_text(page(slug, title, entry, body), encoding="utf-8")
    (OUT / ".nojekyll").write_text("")  # the pages are served as they are
    print(f"site: {len(PAGES)} pages in docs/")


def build_demos():
    """Each tutorial plugin, checked by playing it, and what the page needs to run it."""
    demo = OUT / "demo"
    shutil.rmtree(demo, ignore_errors=True)
    demo.mkdir(parents=True)
    shutil.copy2(ROOT / "web" / "preview" / "worklet.js", demo / "worklet.js")
    for slug in DEMOS:
        folder = SOURCE / "tutorial" / slug
        result = subprocess.run([sys.executable, str(ROOT / "hafen"), "check", str(folder), "--json"],
                                capture_output=True, text=True)
        report = json.loads(result.stdout[result.stdout.index("{"):])
        if not report["ok"]:
            sys.exit(f"site: {slug} does not pass hafen check:\n{result.stdout}")
        plugin = manifest.load(folder)
        target = demo / slug
        (target / "ui").mkdir(parents=True)
        shutil.copy2(ROOT / "build-check" / "dsp" / f"{plugin['file']}.wasm", target / "dsp.wasm")
        (target / "plugin.json").write_text(json.dumps(plugin), encoding="utf-8")
        for name in ("hafen.js", "kit.js", "kit.css", "themes.css"):
            shutil.copy2(ROOT / "ui" / name, target / "ui" / name)
        shutil.copy2(folder / "ui" / "index.html", target / "ui" / "index.html")
        (target / "ui" / "stamp").write_text("1")  # hafen.js asks for it, to reload in development
        print(f"site: {slug} plays, {(target / 'dsp.wasm').stat().st_size} bytes of wasm")


if __name__ == "__main__":
    if "--pages" not in sys.argv:
        build_demos()
    build_pages()
