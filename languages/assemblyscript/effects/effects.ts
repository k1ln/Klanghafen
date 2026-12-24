// Drive, filter, echo and reverb in a row, built from the library in lib/assemblyscript. The
// contract is in core/hafen_dsp.h, the parameters are in plugin.json, the blocks in docs/library.md.
import { Chain, Drive, Echo, Freeverb, Svf } from "hafen";

const CHANNEL: usize = 4096; // bytes: HAFEN_MAX_FRAMES floats

// One per channel. Made once, when the module starts: nothing is allocated while audio runs.
class Side {
  drive: Drive = new Drive(0.2);
  filter: Svf = new Svf();
  echo: Echo = new Echo();
  reverb: Freeverb = new Freeverb();
  chain: Chain = new Chain([this.drive, this.filter, this.echo, this.reverb]);
}

const left = new Side();
const right = new Side();
const sides: StaticArray<Side> = [left, right];
const inputs = memory.data(8192, 16);
const outputs = memory.data(8192, 16);

export function hafen_reset(): void {
  for (let c = 0; c < 2; ++c) {
    const s = unchecked(sides[c]);
    s.filter.clear();
    s.echo.clear();
    s.reverb.clear();
  }
}

export function hafen_prepare(sampleRate: f32): void {
  for (let c = 0; c < 2; ++c) {
    const s = unchecked(sides[c]);
    s.filter.init(sampleRate);
    s.echo.init(sampleRate);
    s.reverb.init(sampleRate);
  }
}

export function hafen_input(bus: i32, channel: i32): usize {
  return inputs + <usize>channel * CHANNEL;
}

export function hafen_output(bus: i32, channel: i32): usize {
  return outputs + <usize>channel * CHANNEL;
}

export function hafen_set_param(id: i32, value: f32): void {
  for (let c = 0; c < 2; ++c) {
    const s = unchecked(sides[c]);
    if (id == 0) s.drive.amount = value / 100;
    if (id == 1) s.filter.set(value);
    if (id == 2) s.echo.set(c == 0 ? 0.25 : 0.375, 0.35, value / 100); // seconds
    if (id == 3) s.reverb.set(0.7, 0.25, value / 100);
  }
}

export function hafen_tail(): i32 {
  return 6 * 48000;
}

export function hafen_process(frames: i32): void {
  for (let c = 0; c < 2; ++c) {
    const s = unchecked(sides[c]);
    const offset = <usize>c * CHANNEL;
    for (let i = 0; i < frames; ++i) {
      const at = offset + (<usize>i << 2);
      const x = s.chain.tick(load<f32>(inputs + at));
      // The right side of the second reverb: wider.
      store<f32>(outputs + at, c == 0 ? x : s.reverb.right);
    }
  }
}
