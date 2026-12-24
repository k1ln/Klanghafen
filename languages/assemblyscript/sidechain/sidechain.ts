// A sidechain compressor in AssemblyScript. The contract is in core/hafen_dsp.h, the parameters
// are in plugin.json.

const CHANNEL: usize = 4096; // bytes: HAFEN_MAX_FRAMES floats

const inputs = memory.data(16384, 16); // two buses of two channels
const outputs = memory.data(8192, 16);

let rate: f32 = 48000;
let envelope: f32 = 0;
let threshold: f32 = -18;
let ratio: f32 = 4;
let attackMs: f32 = 10;
let releaseMs: f32 = 100;
let key: i32 = 0; // the bus the level is taken from: 0 the input, 1 the sidechain

export function hafen_prepare(sampleRate: f32): void {
  rate = sampleRate;
  envelope = 0;
}

export function hafen_input(bus: i32, channel: i32): usize {
  return inputs + <usize>(bus * 2 + channel) * CHANNEL;
}

export function hafen_output(bus: i32, channel: i32): usize {
  return outputs + <usize>channel * CHANNEL;
}

export function hafen_set_param(id: i32, value: f32): void {
  if (id == 0) threshold = value;
  if (id == 1) ratio = value;
  if (id == 2) attackMs = value;
  if (id == 3) releaseMs = value;
  if (id == 4) key = value >= 0.5 ? 1 : 0;
}

export function hafen_reset(): void {
  envelope = 0;
}

function coefficient(ms: f32): f32 {
  return Mathf.exp(<f32>-1 / (ms * 0.001 * rate));
}

export function hafen_process(frames: i32): void {
  const attack = coefficient(attackMs);
  const release = coefficient(releaseMs);
  const keyLeft = hafen_input(key, 0);
  const keyRight = hafen_input(key, 1);
  for (let i = 0; i < frames; ++i) {
    const at = <usize>i << 2;
    const level = Mathf.max(Mathf.abs(load<f32>(keyLeft + at)), Mathf.abs(load<f32>(keyRight + at)));
    envelope = level + (level > envelope ? attack : release) * (envelope - level);
    const over = Mathf.max(<f32>20 * Mathf.log10(Mathf.max(envelope, 1e-6)) - threshold, 0);
    const gain = Mathf.pow(10, -over * (<f32>1 - <f32>1 / ratio) / 20);
    store<f32>(outputs + at, load<f32>(inputs + at) * gain);
    store<f32>(outputs + CHANNEL + at, load<f32>(inputs + CHANNEL + at) * gain);
  }
}
