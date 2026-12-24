# The sound library

Ready made building blocks for audio code: oscillators, envelopes, filters, delays, effects,
reverbs and a few instruments. They are the same in every language, with the same names and the
same numbers: `ctest` plays every block in every language and compares it with the C version.

The code is in [lib/](../lib/). Each block is short, so read it to see what it does, or copy it
into your plugin and change it.

Start from a plugin that uses it:

    ./hafen new my-strings -l rust -t pluck       # plucked strings and a reverb
    ./hafen new my-echo    -l zig  -t effects     # drive, filter, echo and reverb in a row

## The blocks

`rate` is the sample rate from `hafen_prepare`. Frequencies are in Hz, times in seconds.
The names below are C++'s; the table further down says how each language writes them.

| Block | Set up and set | Each sample |
|---|---|---|
| `Noise` | `init()` | `tick()`: white, -1..1 |
| `Osc` | `init(rate)`, `freq(hz)` | `sine()`, `saw()`, `square()`, `triangle()` |
| `Adsr` | `init(rate)`, `set(attack, decay, sustain, release)`, `on()`, `off()`, `active()` | `tick()`: 0..1 |
| `OnePole` | `init(rate)`, `set(hz)` | `tick(x)`: lowpass; `x - tick(x)` is a highpass |
| `DcBlock` | `init()` | `tick(x)` |
| `Biquad` | `init(rate)`, `set(kind, hz, q, db)`: lowpass, highpass, bandpass, notch, peak, lowshelf, highshelf | `tick(x)` |
| `Svf` | `init(rate)`, `set(hz, q)`; safe to sweep fast | `tick(x)`: lowpass; then `band` and `high` |
| `Ladder` | `init(rate)`, `set(hz, resonance, drive)`: the Moog shape, 24 dB an octave; near 1 it sings, drive 1 and up is grittier | `tick(x)` |
| `Delay` | a line of your own size: `write(x)`, `tap(n)`, `read(n)` between two samples | |
| `Echo` | `init(rate)`, `set(time, feedback, mix)`; up to 5 s at 48 kHz | `tick(x)` |
| `Chorus` | `init(rate)`, `set(delayMs, speed, depth, mix)` | `tick(x)`, then `right` |
| `PitchShift` | `init(rate)`, `set(ratio, mix)`: 2 is an octave up | `tick(x)` |
| `Drive` | `amount` 0..1 | `tick(x)`, or the function `drive(x, amount)` |
| `Compressor` | `init(rate)`, `set(thresholdDb, ratio, attack, release)` | `tick(x)`, or `key(x, sidechain)`; `gain` |
| `PrcRev`, `JcRev`, `NRev` | `init(rate)`, `set(t60, mix)`: t60 is how long the tail rings | `tick(x)`, then `right` |
| `Freeverb` | `init(rate)`, `set(room, damp, mix)`, all 0..1 | `tick(x)`, then `right` |
| `Pluck`, `Clarinet`, `Flute` | `init(rate)`, `noteOn(hz, velocity)`, `noteOff()` | `tick()` |

Also: `db(x)` turns decibels into a factor, and `noteHz(key)` turns a MIDI key into Hz.

Three rules hold for every block:

- Call `init` in `hafen_prepare`, before anything else. Until then a block is all zeros.
- `clear()` silences a block and keeps its settings: use it in `hafen_reset`.
- Nothing allocates while audio runs. Make blocks once: as globals, or in AssemblyScript at the
  top level.

A stereo block (chorus and the reverbs) returns the left sample and keeps the right one in `right`.

## In your language

| Language | Get it | Set up | Notes | Send a sample through effects |
|---|---|---|---|---|
| C | `#include "hafen_lib.h"` | `hf_osc_init(&osc, rate)` | `hf_pluck_note_on(&p, hz, v)` | `hf_svf_tick(&filter, hf_osc_saw(&osc))` |
| C++ | `#include "hafen_lib.hpp"` | `osc.init(rate)` | `p.note_on(hz, v)` | `osc.saw() >> filter >> reverb` |
| Rust | `use hafen_dsp::*;` | `osc.init(rate)` | `p.note_on(hz, v)` | `osc.saw().pipe(&mut filter).pipe(&mut reverb)` |
| Zig | `@import("hafen")` | `osc.init(rate)` | `p.noteOn(hz, v)` | `hf.pipe(osc.saw(), .{ &filter, &reverb })` |
| Nim | `import hafen` | `osc.init(rate)` | `p.noteOn(hz, v)` | `osc.saw().through(filter).through(reverb)` |
| D | `import hafen;` | `osc.initialize(rate)` | `p.noteOn(hz, v)` | `osc.saw().through(filter).through(reverb)` |
| Go | `import "hafenplugin/hafen"` | `osc.Init(rate)` | `p.NoteOn(hz, v)` | `hafen.Chain{&filter, &reverb}.Tick(osc.Saw())` |
| AssemblyScript | `import { Osc } from "hafen"` | `osc.init(rate)` | `p.noteOn(hz, v)` | `new Chain([filter, reverb]).tick(osc.saw())` |

Where they differ:

- **C:** every function is `hf_<block>_<what>`, `db` is `hf_db`, `noteHz` is `hf_note_hz`, and a
  filter kind is `HF_LOWPASS` and so on. **C++** uses `hf_db` and `hf_note_hz` too, and puts the
  blocks in `namespace hf`.
- **Rust:** `db`, `note_hz`; blocks are made with `Osc::new()`, which works in a `static`.
- **Go:** every name starts with a capital: `Db`, `NoteHz`, `Freeverb.Right`. `Drive` is a
  function there, and the effect is called `Overdrive`. Make a `Chain` once, not in every block.
- **A delay line:** C `hf_delay_init(&d, memory, size)`, C++ `hf::Delay<size>`, Rust
  `Delay<SIZE>`, Zig `hf.Delay(size)`, Nim `Delay[size]`, D `Delay!size`, Go `d.Init(buffer)`,
  AssemblyScript `new Delay(size)`.

## Faust

Faust brings its own, much larger library: `import("stdfaust.lib");` and pipe with `:`. These are
the counterparts of the blocks above; see [Faust's libraries](https://faustlibraries.grame.fr/).

| Here | In Faust |
|---|---|
| `Osc` | `os.osc(f)`, `os.sawtooth(f)`, `os.square(f)`, `os.triangle(f)` |
| `Noise` | `no.noise` |
| `Adsr` | `en.adsr(a, d, s, r, gate)` |
| `Biquad`, `Svf` | `fi.lowpass(order, hz)`, `fi.highpass`, `fi.resonlp`, `fi.svf.lp(hz, q)` |
| `DcBlock` | `fi.dcblocker` |
| `Ladder` | `ve.moog_vcf(resonance, hz)`, `ve.moogLadder(normFreq, q)` |
| `Delay`, `Echo` | `de.delay(max, n)`, `de.fdelay`, `ef.echo` |
| `Compressor` | `co.compressor_mono(ratio, threshold, attack, release)` |
| reverbs | `re.jcrev`, `re.mono_freeverb`, `re.stereo_freeverb`, `dm.zita_light` |
| `Pluck`, `Clarinet`, `Flute` | `pm.ks`, `pm.clarinetModel`, `pm.fluteModel` |

[languages/faust/pluck](../languages/faust/pluck/pluck.dsp) and
[effects](../languages/faust/effects/effects.dsp) are the same two starters written this way.

## Where it comes from, and what to know

The reverbs, chorus, pitch shifter and the three instruments are ports of the
[Synthesis ToolKit (STK)](https://github.com/thestk/stk) by Perry R. Cook and Gary P. Scavone, from
Stanford's CCRMA. Its license is in [lib/LICENSE-STK.txt](../lib/LICENSE-STK.txt). Freeverb is by
Jezar at Dreampoint (public domain). The biquad formulas are Robert Bristow-Johnson's, the state
variable filter is Andrew Simper's. The ladder follows Stilson and Smith's model of the Moog filter
(CCRMA).

- This is a part of STK, not all of it. Many of its instruments play sample files, which a plugin
  here would have to carry.
- `Flute` plays 25 to 30 cents sharp. That is how STK's model behaves; tune it by asking for a
  slightly lower frequency if that matters.
- `Pluck` and `Flute` go down to 40 Hz.
- Settings take effect at once. To change a delay time or a level without clicks, move it in small
  steps, for example through a `OnePole`.
