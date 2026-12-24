// See core/test/library/c/kit.c: the same blocks, the same way.
import {
  Adsr, Biquad, Chain, Chorus, Clarinet, Compressor, DcBlock, Delay, Drive, Echo, Flute, Freeverb,
  JcRev, Kind, Ladder, NRev, Noise, OnePole, Osc, PitchShift, Pluck, PrcRev, Svf,
} from "hafen";

const outputs = memory.data(8192, 16);
let rate: f32 = 0;
let block: i32 = 0;
let t: i32 = 0;

const noise = new Noise();
const source = new Osc();
const osc = new Osc();
const adsr = new Adsr();
const onepole = new OnePole();
const dcblock = new DcBlock();
const biquad = new Biquad();
const svf = new Svf();
const delay = new Delay(4096);
const echo = new Echo();
const chorus = new Chorus();
const pitch = new PitchShift();
const driven = new Chain([new Drive(0.6)]);
const compressor = new Compressor();
const prcrev = new PrcRev();
const jcrev = new JcRev();
const nrev = new NRev();
const freeverb = new Freeverb();
const pluck = new Pluck();
const clarinet = new Clarinet();
const flute = new Flute();
const ladder = new Ladder();

function start(): void {
  t = 0;
  noise.init();
  source.init(rate);
  source.freq(110);
  osc.init(rate);
  osc.freq(1234);
  if (block == 4) {
    adsr.init(rate);
    adsr.set(0.01, 0.05, 0.5, 0.1);
    adsr.on();
  } else if (block == 5) {
    onepole.init(rate);
    onepole.set(800);
  } else if (block == 6) {
    dcblock.init();
  } else if (block >= 7 && block <= 13) {
    biquad.init(rate);
    biquad.set(<Kind>(block - 7), 900, 2, 6);
  } else if (block >= 14 && block <= 16) {
    svf.init(rate);
    svf.set(700, 4);
  } else if (block == 17) {
    delay.init();
  } else if (block == 18) {
    echo.init(rate);
    echo.set(0.11, 0.5, 0.5);
  } else if (block == 19) {
    chorus.init(rate);
    chorus.set(15, 1.5, 0.3, 0.5);
  } else if (block == 20) {
    pitch.init(rate);
    pitch.set(1.5, 0.8);
  } else if (block == 22) {
    compressor.init(rate);
  } else if (block == 23) {
    prcrev.init(rate);
    prcrev.set(1.5, 0.4);
  } else if (block == 24) {
    jcrev.init(rate);
    jcrev.set(1.5, 0.4);
  } else if (block == 25) {
    nrev.init(rate);
    nrev.set(1.5, 0.4);
  } else if (block == 26) {
    freeverb.init(rate);
    freeverb.set(0.6, 0.4, 0.5);
  } else if (block == 27) {
    pluck.init(rate);
    pluck.noteOn(220, 0.8);
  } else if (block == 28) {
    clarinet.init(rate);
    clarinet.noteOn(220, 0.8);
  } else if (block == 29) {
    flute.init(rate);
    flute.noteOn(440, 0.8);
  } else if (block == 30) {
    ladder.init(rate);
    ladder.set(700, 0.8, 2);
  }
}

export function hafen_prepare(sampleRate: f32): void {
  rate = sampleRate;
  block = 0;
  start();
}
export function hafen_output(bus: i32, channel: i32): usize {
  return outputs + <usize>channel * 4096;
}
export function hafen_set_param(id: i32, value: f32): void {
  block = <i32>value;
  start();
}

export function hafen_process(frames: i32): void {
  for (let i = 0; i < frames; ++i, ++t) {
    let x: f32 = 0;
    if (t < 4800) {
      x = <f32>0.4 * source.saw();
      x += <f32>0.1 * noise.tick();
    }
    const release = t == 12000;
    let left: f32 = 0;
    let right: f32 = 0;
    switch (block) {
      case 0: left = osc.sine(); break;
      case 1: left = osc.saw(); break;
      case 2: left = osc.square(); break;
      case 3: left = osc.triangle(); break;
      case 4: if (release) adsr.off(); left = adsr.tick(); break;
      case 5: left = onepole.tick(x); break;
      case 6: left = dcblock.tick(x + <f32>0.2); break;
      case 7: case 8: case 9: case 10: case 11: case 12: case 13: left = biquad.tick(x); break;
      case 14: left = svf.tick(x); break;
      case 15: svf.tick(x); left = svf.band; break;
      case 16: svf.tick(x); left = svf.high; break;
      case 17: delay.write(x); left = delay.read(1000.25); right = delay.tap(7); break;
      case 18: left = echo.tick(x); break;
      case 19: left = chorus.tick(x); right = chorus.right; break;
      case 20: left = pitch.tick(x); break;
      case 21: left = driven.tick(x); break;
      case 22: left = compressor.tick(x); break;
      case 23: left = prcrev.tick(x); right = prcrev.right; break;
      case 24: left = jcrev.tick(x); right = jcrev.right; break;
      case 25: left = nrev.tick(x); right = nrev.right; break;
      case 26: left = freeverb.tick(x); right = freeverb.right; break;
      case 27: if (release) pluck.noteOff(); left = pluck.tick(); break;
      case 28: if (release) clarinet.noteOff(); left = clarinet.tick(); break;
      case 29: if (release) flute.noteOff(); left = flute.tick(); break;
      case 30: left = ladder.tick(x); break;
    }
    store<f32>(outputs + (<usize>i << 2), left);
    store<f32>(outputs + 4096 + (<usize>i << 2), right);
  }
}
