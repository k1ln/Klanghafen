// Plucked strings in a reverb, built from the library in lib/assemblyscript. The contract is in
// core/hafen_dsp.h, the parameters are in plugin.json, the blocks in docs/library.md.
import { DcBlock, Freeverb, Pluck, db, noteHz } from "hafen";

const CHANNEL: usize = 4096; // bytes: HAFEN_MAX_FRAMES floats
const STRINGS: i32 = 6;

class GuitarString {
  pluck: Pluck = new Pluck();
  noteId: i32 = 0;
  channel: i32 = 0;
  key: i32 = -1; // -1: let go
}

// Made once, when the module starts: nothing is allocated while audio runs.
const strings = new StaticArray<GuitarString>(STRINGS);
for (let i = 0; i < STRINGS; ++i) unchecked(strings[i] = new GuitarString());
const centre = new DcBlock(); // takes out the constant offset a pluck leaves
const reverb = new Freeverb();
const outputs = memory.data(8192, 16);

let next: i32 = 0;
let amount: f32 = 0.3;
let room: f32 = 0.7;
let level: f32 = 0.5;

// -1 in a note off means "any".
function matches(wanted: i32, actual: i32): bool {
  return wanted == -1 || wanted == actual;
}

export function hafen_reset(): void {
  for (let i = 0; i < STRINGS; ++i) {
    const s = unchecked(strings[i]);
    s.pluck.clear();
    s.key = -1;
  }
  centre.clear();
  reverb.clear();
}

export function hafen_prepare(sampleRate: f32): void {
  for (let i = 0; i < STRINGS; ++i) unchecked(strings[i]).pluck.init(sampleRate);
  centre.init();
  reverb.init(sampleRate);
  hafen_reset();
}

export function hafen_output(bus: i32, channel: i32): usize {
  return outputs + <usize>channel * CHANNEL;
}

export function hafen_set_param(id: i32, value: f32): void {
  if (id == 0) amount = value / 100;
  if (id == 1) room = value / 100;
  if (id == 2) level = db(value);
  reverb.set(room, 0.25, amount);
}

export function hafen_note_on(noteId: i32, channel: i32, key: i32, velocity: f32): void {
  const s = unchecked(strings[next]); // the strings take turns
  next = (next + 1) % STRINGS;
  s.noteId = noteId;
  s.channel = channel;
  s.key = key;
  s.pluck.noteOn(noteHz(<f32>key), velocity);
}

export function hafen_note_off(noteId: i32, channel: i32, key: i32, velocity: f32): void {
  for (let i = 0; i < STRINGS; ++i) {
    const s = unchecked(strings[i]);
    if (s.key >= 0 && matches(noteId, s.noteId) && matches(channel, s.channel) && matches(key, s.key)) {
      s.pluck.noteOff();
      s.key = -1;
    }
  }
}

export function hafen_tail(): i32 {
  return 6 * 48000;
}

export function hafen_process(frames: i32): void {
  for (let i = 0; i < frames; ++i) {
    let x: f32 = 0;
    for (let s = 0; s < STRINGS; ++s) x += unchecked(strings[s]).pluck.tick();
    const at = outputs + (<usize>i << 2);
    store<f32>(at, level * reverb.tick(centre.tick(x)));
    store<f32>(at + CHANNEL, level * reverb.right);
  }
}
