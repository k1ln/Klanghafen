// A synth in AssemblyScript: 8 sine voices, per-note tuning and pitch bend. The contract is in
// core/hafen_dsp.h, the parameters are in plugin.json.

const CHANNEL: usize = 4096; // bytes: HAFEN_MAX_FRAMES floats
const TUNING: i32 = 2; // HAFEN_EXPRESSION_TUNING
const VOICES: i32 = 8;

class Voice {
  active: bool = false;
  released: bool = false;
  noteId: i32 = -1;
  channel: i32 = 0;
  key: i32 = 0;
  velocity: f32 = 0;
  tuning: f32 = 0;
  phase: f32 = 0;
  envelope: f32 = 0;
  fall: f32 = 0;
  age: u32 = 0;

  // -1 in a note off or an expression means "any".
  is(noteId: i32, channel: i32, key: i32): bool {
    return this.active && matches(noteId, this.noteId) && matches(channel, this.channel) && matches(key, this.key);
  }
}

function matches(wanted: i32, actual: i32): bool {
  return wanted == -1 || wanted == actual;
}

// Made once, when the module starts: nothing is allocated while audio runs.
const voices = new StaticArray<Voice>(VOICES);
for (let i = 0; i < VOICES; ++i) unchecked(voices[i] = new Voice());

const outputs = memory.data(8192, 16);
const bend = memory.data(64, 16); // semitones, one f32 per MIDI channel

let rate: f32 = 48000;
let attackMs: f32 = 5;
let releaseMs: f32 = 100;
let level: f32 = 0.25;
let notes: u32 = 0;

export function hafen_reset(): void {
  for (let i = 0; i < VOICES; ++i) unchecked(voices[i]).active = false;
  memory.fill(bend, 0, 64);
}

export function hafen_prepare(sampleRate: f32): void {
  rate = sampleRate;
  hafen_reset();
}

export function hafen_output(bus: i32, channel: i32): usize {
  return outputs + <usize>channel * CHANNEL;
}

export function hafen_set_param(id: i32, value: f32): void {
  if (id == 0) attackMs = value;
  if (id == 1) releaseMs = value;
  if (id == 2) level = Mathf.pow(10, value / 20);
}

export function hafen_note_on(noteId: i32, channel: i32, key: i32, velocity: f32): void {
  let voice = unchecked(voices[0]);
  for (let i = 0; i < VOICES; ++i) { // a free voice, or else the oldest
    const v = unchecked(voices[i]);
    if (!v.active) {
      voice = v;
      break;
    }
    if (v.age < voice.age) voice = v;
  }
  voice.active = true;
  voice.released = false;
  voice.noteId = noteId;
  voice.channel = channel;
  voice.key = key;
  voice.velocity = velocity;
  voice.tuning = 0;
  voice.phase = 0;
  voice.envelope = 0;
  voice.age = ++notes;
}

export function hafen_note_off(noteId: i32, channel: i32, key: i32, velocity: f32): void {
  for (let i = 0; i < VOICES; ++i) {
    const v = unchecked(voices[i]);
    if (v.is(noteId, channel, key) && !v.released) {
      v.released = true;
      v.fall = v.envelope / (releaseMs * 0.001 * rate);
    }
  }
}

export function hafen_note_expression(noteId: i32, channel: i32, key: i32, expression: i32, value: f32): void {
  if (expression != TUNING) return;
  for (let i = 0; i < VOICES; ++i) {
    const v = unchecked(voices[i]);
    if (v.is(noteId, channel, key)) v.tuning = value;
  }
}

export function hafen_midi(status: i32, data1: i32, data2: i32): void {
  if ((status & 0xf0) != 0xe0) return; // pitch bend, by 2 semitones
  store<f32>(bend + (<usize>(status & 0x0f) << 2), <f32>2 * <f32>(((data2 << 7) | data1) - 8192) / 8192);
}

export function hafen_tail(): i32 {
  return <i32>(releaseMs * 0.001 * rate) + 1;
}

export function hafen_process(frames: i32): void {
  const rise = <f32>1 / (attackMs * 0.001 * rate);
  memory.fill(outputs, 0, <usize>frames << 2);
  for (let n = 0; n < VOICES; ++n) {
    const v = unchecked(voices[n]);
    if (!v.active) continue;
    const semitones = <f32>(v.key - 69) + v.tuning + load<f32>(bend + (<usize>(v.channel & 0x0f) << 2));
    const step = <f32>440 * Mathf.pow(2, semitones / 12) / rate;
    for (let i = 0; i < frames; ++i) {
      if (v.released) {
        v.envelope -= v.fall;
        if (v.envelope <= 0) {
          v.active = false;
          break;
        }
      } else {
        v.envelope = Mathf.min(v.envelope + rise, 1);
      }
      const at = outputs + (<usize>i << 2);
      store<f32>(at, load<f32>(at) + Mathf.sin(<f32>6.2831853 * v.phase) * v.envelope * v.velocity * level);
      v.phase += step;
      v.phase -= Mathf.floor(v.phase);
    }
  }
  memory.copy(outputs + CHANNEL, outputs, <usize>frames << 2);
}
