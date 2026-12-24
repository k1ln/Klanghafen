// Gain in AssemblyScript. The contract is in core/hafen_dsp.h.

const MAX_FRAMES: i32 = 1024;

const left = memory.data(4096, 16); // MAX_FRAMES * 4 bytes
const right = memory.data(4096, 16);
let db: f32 = 0; // parameter 0
let current: f32 = 1;
let snap = true;

export function hafen_prepare(sampleRate: f32): void {
  snap = true;
}

export function hafen_buffer(channel: i32): usize {
  return channel == 0 ? left : right;
}

export function hafen_set_param(index: i32, value: f32): void {
  if (index == 0) db = value;
}

function apply(buffer: usize, frames: i32, step: f32): void {
  for (let i = 0; i < frames; ++i) {
    const at = buffer + (<usize>i << 2);
    store<f32>(at, load<f32>(at) * (current + step * <f32>(i + 1)));
  }
}

export function hafen_process(frames: i32): void {
  const end = Mathf.pow(10, db / 20);
  if (snap) {
    current = end;
    snap = false;
  }
  const step = (end - current) / <f32>frames;
  apply(left, frames, step);
  apply(right, frames, step);
  current = end;
}
