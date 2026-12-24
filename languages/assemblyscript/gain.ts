// Gain in AssemblyScript. The contract is in core/hafen_dsp.h, the parameters are in plugin.json.

const MAX_FRAMES: i32 = 1024;

const inLeft = memory.data(4096, 16); // MAX_FRAMES * 4 bytes
const inRight = memory.data(4096, 16);
const outLeft = memory.data(4096, 16);
const outRight = memory.data(4096, 16);
let db: f32 = 0; // parameter 0
let current: f32 = 1;
let snap = true;

export function hafen_prepare(sampleRate: f32): void {
  snap = true;
}

export function hafen_input(bus: i32, channel: i32): usize {
  return channel == 0 ? inLeft : inRight;
}

export function hafen_output(bus: i32, channel: i32): usize {
  return channel == 0 ? outLeft : outRight;
}

export function hafen_set_param(id: i32, value: f32): void {
  if (id == 0) db = value;
}

function apply(input: usize, output: usize, frames: i32, step: f32): void {
  for (let i = 0; i < frames; ++i) {
    const at = <usize>i << 2;
    store<f32>(output + at, load<f32>(input + at) * (current + step * <f32>(i + 1)));
  }
}

export function hafen_process(frames: i32): void {
  const end = Mathf.pow(10, db / 20);
  if (snap) {
    current = end;
    snap = false;
  }
  const step = (end - current) / <f32>frames;
  apply(inLeft, outLeft, frames, step);
  apply(inRight, outRight, frames, step);
  current = end;
}
