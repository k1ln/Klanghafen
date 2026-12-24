// Klanghafen's building blocks in AssemblyScript. The same blocks with the same numbers as
// lib/c/hafen_lib.h; docs/library.md lists them.
//
//   import { Osc, Svf, Freeverb, Chain } from "hafen";
//   const osc = new Osc();                  // make blocks at the top level: never while audio runs
//   osc.init(sampleRate);                   // in hafen_prepare
//   const x = reverb.tick(filter.tick(osc.saw()));
//   const chain = new Chain([filter, reverb]); chain.tick(x);
//
// The reverbs, chorus, pitch shifter and instruments are ports of the Synthesis ToolKit (STK)
// by Perry R. Cook and Gary P. Scavone: lib/LICENSE-STK.txt.

const TAU: f32 = 6.28318530718;
const PI: f32 = 3.14159265359;

function clamp(x: f32, low: f32, high: f32): f32 {
  return x < low ? low : x > high ? high : x;
}
export function db(value: f32): f32 {
  return Mathf.pow(10, value / 20);
}
export function noteHz(key: f32): f32 {
  return <f32>440 * Mathf.pow(2, (key - 69) / 12);
}

/** Something one sample goes into and one comes out of. */
export class Effect {
  tick(x: f32): f32 {
    return x;
  }
}

/** Sends a sample through its effects, one after the other. */
export class Chain extends Effect {
  private effects: StaticArray<Effect>;
  constructor(effects: Effect[]) {
    super();
    this.effects = StaticArray.fromArray<Effect>(effects);
  }
  tick(x: f32): f32 {
    for (let i = 0; i < this.effects.length; ++i) x = unchecked(this.effects[i]).tick(x);
    return x;
  }
}

/** White noise, -1..1, the same series every time. */
export class Noise {
  private state: u32 = 0;
  init(): void {
    this.state = 22222;
  }
  tick(): f32 {
    this.state = this.state * 1664525 + 1013904223;
    return <f32><i32>this.state / <f32>2147483648.0;
  }
}

function blep(t: f32, step: f32): f32 {
  if (t < step) {
    t /= step;
    return t + t - t * t - 1;
  }
  if (t > 1 - step) {
    t = (t - 1) / step;
    return t * t + t + t + 1;
  }
  return 0;
}

/** Sine, and saw and square without aliasing (polyBLEP). */
export class Osc {
  private rate: f32 = 0;
  private phase: f32 = 0;
  private step: f32 = 0;

  freq(hz: f32): void {
    this.step = hz / this.rate;
  }
  clear(): void {
    this.phase = 0;
  }
  init(rate: f32): void {
    this.rate = rate;
    this.freq(440);
    this.clear();
  }
  private advance(): void {
    this.phase += this.step;
    this.phase -= Mathf.floor(this.phase);
  }
  sine(): f32 {
    const y = Mathf.sin(TAU * this.phase);
    this.advance();
    return y;
  }
  saw(): f32 {
    const y = <f32>2 * this.phase - 1 - blep(this.phase, this.step);
    this.advance();
    return y;
  }
  square(): f32 {
    let half = this.phase + <f32>0.5;
    half -= Mathf.floor(half);
    const naive: f32 = this.phase < 0.5 ? 1 : -1;
    const y = naive + blep(this.phase, this.step) - blep(half, this.step);
    this.advance();
    return y;
  }
  triangle(): f32 {
    const y = <f32>1 - <f32>4 * Mathf.abs(this.phase - <f32>0.5);
    this.advance();
    return y;
  }
}

/** Envelope. Times in seconds, sustain 0..1. */
export class Adsr {
  private rate: f32 = 0;
  private attack: f32 = 0;
  private decay: f32 = 0;
  private sustain: f32 = 0;
  private release: f32 = 0;
  private value: f32 = 0;
  private fall: f32 = 0;
  private stage: i32 = 0; // 0 idle, 1 attack, 2 decay, 3 sustain, 4 release

  set(attack: f32, decay: f32, sustain: f32, release: f32): void {
    this.attack = attack;
    this.decay = decay;
    this.sustain = sustain;
    this.release = release;
  }
  clear(): void {
    this.value = 0;
    this.stage = 0;
  }
  init(rate: f32): void {
    this.rate = rate;
    this.set(0.005, 0.1, 0.7, 0.2);
    this.clear();
  }
  on(): void {
    this.stage = 1;
  }
  off(): void {
    if (this.stage != 0) {
      this.stage = 4;
      this.fall = this.value / Mathf.max(1, this.release * this.rate);
    }
  }
  active(): bool {
    return this.stage != 0;
  }
  tick(): f32 {
    if (this.stage == 1) {
      this.value += <f32>1 / Mathf.max(1, this.attack * this.rate);
      if (this.value >= 1) {
        this.value = 1;
        this.stage = 2;
      }
    } else if (this.stage == 2) {
      this.value -= (<f32>1 - this.sustain) / Mathf.max(1, this.decay * this.rate);
      if (this.value <= this.sustain) {
        this.value = this.sustain;
        this.stage = 3;
      }
    } else if (this.stage == 3) {
      this.value = this.sustain;
    } else if (this.stage == 4) {
      this.value -= this.fall;
      if (this.value <= 0) {
        this.value = 0;
        this.stage = 0;
      }
    }
    return this.value;
  }
}

/** One pole lowpass; x - lowpass is a highpass. */
export class OnePole extends Effect {
  private rate: f32 = 0;
  private a: f32 = 0;
  private y: f32 = 0;

  set(hz: f32): void {
    this.a = Mathf.exp(-TAU * hz / this.rate);
  }
  clear(): void {
    this.y = 0;
  }
  init(rate: f32): void {
    this.rate = rate;
    this.set(1000);
    this.clear();
  }
  tick(x: f32): f32 {
    this.y = (<f32>1 - this.a) * x + this.a * this.y;
    return this.y;
  }
}

export class DcBlock extends Effect {
  private x1: f32 = 0;
  private y1: f32 = 0;

  clear(): void {
    this.x1 = 0;
    this.y1 = 0;
  }
  init(): void {
    this.clear();
  }
  tick(x: f32): f32 {
    this.y1 = x - this.x1 + <f32>0.995 * this.y1;
    this.x1 = x;
    return this.y1;
  }
}

export enum Kind {
  Lowpass,
  Highpass,
  Bandpass,
  Notch,
  Peak,
  Lowshelf,
  Highshelf,
}

/** Biquad, with the formulas of Robert Bristow-Johnson's audio EQ cookbook. */
export class Biquad extends Effect {
  private rate: f32 = 0;
  private b0: f32 = 0;
  private b1: f32 = 0;
  private b2: f32 = 0;
  private a1: f32 = 0;
  private a2: f32 = 0;
  private x1: f32 = 0;
  private x2: f32 = 0;
  private y1: f32 = 0;
  private y2: f32 = 0;

  /** q: resonance (0.707 is flat); gainDb: boost or cut of Peak and the shelves. */
  set(kind: Kind, hz: f32, q: f32 = 0.707, gainDb: f32 = 0): void {
    const w = TAU * clamp(hz, 10, this.rate * <f32>0.49) / this.rate;
    const cw = Mathf.cos(w);
    const sw = Mathf.sin(w);
    const alpha = sw / (<f32>2 * q);
    const a = Mathf.pow(10, gainDb / 40);
    const s = <f32>2 * Mathf.sqrt(a) * alpha;
    let a0 = <f32>1 + alpha;
    let a1 = <f32>-2 * cw;
    let a2 = <f32>1 - alpha;
    let b0: f32 = 0;
    let b1: f32 = 0;
    let b2: f32 = 0;
    if (kind == Kind.Highpass) {
      b0 = (<f32>1 + cw) / 2;
      b1 = -(<f32>1 + cw);
      b2 = b0;
    } else if (kind == Kind.Bandpass) {
      b0 = alpha;
      b2 = -alpha;
    } else if (kind == Kind.Notch) {
      b0 = 1;
      b1 = <f32>-2 * cw;
      b2 = 1;
    } else if (kind == Kind.Peak) {
      b0 = <f32>1 + alpha * a;
      b1 = <f32>-2 * cw;
      b2 = <f32>1 - alpha * a;
      a0 = <f32>1 + alpha / a;
      a2 = <f32>1 - alpha / a;
    } else if (kind == Kind.Lowshelf) {
      b0 = a * ((a + 1) - (a - 1) * cw + s);
      b1 = <f32>2 * a * ((a - 1) - (a + 1) * cw);
      b2 = a * ((a + 1) - (a - 1) * cw - s);
      a0 = (a + 1) + (a - 1) * cw + s;
      a1 = <f32>-2 * ((a - 1) + (a + 1) * cw);
      a2 = (a + 1) + (a - 1) * cw - s;
    } else if (kind == Kind.Highshelf) {
      b0 = a * ((a + 1) + (a - 1) * cw + s);
      b1 = <f32>-2 * a * ((a - 1) + (a + 1) * cw);
      b2 = a * ((a + 1) + (a - 1) * cw - s);
      a0 = (a + 1) - (a - 1) * cw + s;
      a1 = <f32>2 * ((a - 1) - (a + 1) * cw);
      a2 = (a + 1) - (a - 1) * cw - s;
    } else {
      b0 = (<f32>1 - cw) / 2;
      b1 = <f32>1 - cw;
      b2 = b0;
    }
    this.b0 = b0 / a0;
    this.b1 = b1 / a0;
    this.b2 = b2 / a0;
    this.a1 = a1 / a0;
    this.a2 = a2 / a0;
  }
  clear(): void {
    this.x1 = 0;
    this.x2 = 0;
    this.y1 = 0;
    this.y2 = 0;
  }
  init(rate: f32): void {
    this.rate = rate;
    this.set(Kind.Lowpass, 1000);
    this.clear();
  }
  tick(x: f32): f32 {
    const y = this.b0 * x + this.b1 * this.x1 + this.b2 * this.x2 - this.a1 * this.y1 - this.a2 * this.y2;
    this.x2 = this.x1;
    this.x1 = x;
    this.y2 = this.y1;
    this.y1 = y;
    return y;
  }
}

/** State variable filter (Andrew Simper): safe to sweep fast. tick returns the lowpass. */
export class Svf extends Effect {
  private rate: f32 = 0;
  private k: f32 = 0;
  private a1: f32 = 0;
  private a2: f32 = 0;
  private a3: f32 = 0;
  private ic1: f32 = 0;
  private ic2: f32 = 0;
  low: f32 = 0;
  band: f32 = 0;
  high: f32 = 0;

  set(hz: f32, q: f32 = 0.707): void {
    const g = Mathf.tan(PI * clamp(hz, 10, this.rate * <f32>0.49) / this.rate);
    this.k = <f32>1 / q;
    this.a1 = <f32>1 / (<f32>1 + g * (g + this.k));
    this.a2 = g * this.a1;
    this.a3 = g * this.a2;
  }
  clear(): void {
    this.ic1 = 0;
    this.ic2 = 0;
    this.low = 0;
    this.band = 0;
    this.high = 0;
  }
  init(rate: f32): void {
    this.rate = rate;
    this.set(1000);
    this.clear();
  }
  tick(x: f32): f32 {
    const v3 = x - this.ic2;
    const v1 = this.a1 * this.ic1 + this.a2 * v3;
    const v2 = this.ic2 + this.a2 * this.ic1 + this.a3 * v3;
    this.ic1 = <f32>2 * v1 - this.ic1;
    this.ic2 = <f32>2 * v2 - this.ic2;
    this.low = v2;
    this.band = v1;
    this.high = x - this.k * v1 - v2;
    return v2;
  }
}

/** Moog style ladder, 24 dB an octave (Stilson and Smith). Resonance 0..1 (near 1 it sings by
 *  itself), drive 1 and up pushes the input into tanh. */
export class Ladder extends Effect {
  private rate: f32 = 0;
  private p: f32 = 0;
  private k: f32 = 0;
  private r: f32 = 0;
  private drive: f32 = 0;
  private scale: f32 = 0;
  private prev: f32 = 0;
  private oldx: f32 = 0;
  private y1: f32 = 0;
  private y2: f32 = 0;
  private y3: f32 = 0;
  private y4: f32 = 0;
  private old1: f32 = 0;
  private old2: f32 = 0;
  private old3: f32 = 0;

  init(rate: f32): void {
    this.rate = rate;
    this.set(1000, 0.3);
    this.clear();
  }
  set(hz: f32, resonance: f32, drive: f32 = 1): void {
    const twice = this.rate * 2; // it runs at twice the rate
    const w = <f32>2 * clamp(hz, 20, twice * <f32>0.45) / twice;
    this.p = w * (<f32>1.8 - <f32>0.8 * w);
    this.k = <f32>2 * this.p - 1;
    const t = (<f32>1 - this.p) * <f32>1.386249;
    const t2 = <f32>12 + t * t;
    this.r = resonance * (t2 + <f32>6 * t) / (t2 - <f32>6 * t);
    this.drive = drive < <f32>0.001 ? <f32>0.001 : drive;
    this.scale = <f32>1 / Mathf.tanh(this.drive);
  }
  clear(): void {
    this.prev = 0;
    this.oldx = 0;
    this.y1 = 0;
    this.y2 = 0;
    this.y3 = 0;
    this.y4 = 0;
    this.old1 = 0;
    this.old2 = 0;
    this.old3 = 0;
  }
  tick(x: f32): f32 {
    const driven = Mathf.tanh(this.drive * x) * this.scale;
    let sum: f32 = 0;
    for (let half = 1; half <= 2; half++) {
      const input = this.prev + (driven - this.prev) * <f32>0.5 * <f32>half - this.r * this.y4;
      this.y1 = input * this.p + this.oldx * this.p - this.k * this.y1;
      this.y2 = this.y1 * this.p + this.old1 * this.p - this.k * this.y2;
      this.y3 = this.y2 * this.p + this.old2 * this.p - this.k * this.y3;
      this.y4 = this.y3 * this.p + this.old3 * this.p - this.k * this.y4;
      this.y4 -= this.y4 * this.y4 * this.y4 / <f32>6;
      this.oldx = input;
      this.old1 = this.y1;
      this.old2 = this.y2;
      this.old3 = this.y3;
      sum += this.y4;
    }
    this.prev = driven;
    if (!(Mathf.abs(sum) < 1000)) { // it ran away
      this.clear();
      return 0;
    }
    return sum * <f32>0.5;
  }
}

/** A delay line of n samples. */
export class Delay {
  private data: StaticArray<f32>;
  private at: i32 = 0;

  constructor(size: i32) {
    this.data = new StaticArray<f32>(size);
  }
  clear(): void {
    this.data.fill(0);
    this.at = 0;
  }
  init(): void {
    this.clear();
  }
  write(x: f32): void {
    unchecked(this.data[this.at] = x);
    this.at = this.at + 1 == this.data.length ? 0 : this.at + 1;
  }
  /** The sample written `back` writes before the last one; 0 is the last. */
  tap(back: i32): f32 {
    let i = this.at - 1 - back;
    if (i < 0) i += this.data.length;
    return unchecked(this.data[i]);
  }
  /** The same between two samples. */
  read(back: f32): f32 {
    const i = <i32>back;
    const frac = back - <f32>i;
    return this.tap(i) * (<f32>1 - frac) + this.tap(i + 1) * frac;
  }
}

const ECHO_SIZE: i32 = 262144;

/** Echo, up to 5 seconds at 48 kHz. Time in seconds, feedback and mix 0..1. */
export class Echo extends Effect {
  private rate: f32 = 0;
  private time: f32 = 0;
  private feedback: f32 = 0;
  private mix: f32 = 0;
  private line: Delay = new Delay(ECHO_SIZE);

  set(time: f32, feedback: f32, mix: f32): void {
    this.time = clamp(time * this.rate, 1, <f32>(ECHO_SIZE - 2));
    this.feedback = feedback;
    this.mix = mix;
  }
  clear(): void {
    this.line.clear();
  }
  init(rate: f32): void {
    this.rate = rate;
    this.clear();
    this.set(0.3, 0.35, 0.3);
  }
  tick(x: f32): f32 {
    const wet = this.line.read(this.time - 1);
    this.line.write(x + wet * this.feedback);
    return x + (wet - x) * this.mix;
  }
}

const CHORUS_SIZE: i32 = 16384;

/** Chorus (STK). Delay in milliseconds (up to 50), sweep speed in Hz, depth and mix 0..1. */
export class Chorus extends Effect {
  private rate: f32 = 0;
  private base: f32 = 0;
  private depth: f32 = 0;
  private mix: f32 = 0;
  right: f32 = 0;
  private lfoLeft: Osc = new Osc();
  private lfoRight: Osc = new Osc();
  private lineLeft: Delay = new Delay(CHORUS_SIZE);
  private lineRight: Delay = new Delay(CHORUS_SIZE);

  set(delayMs: f32, speed: f32, depth: f32, mix: f32): void {
    this.base = clamp(delayMs * <f32>0.001 * this.rate, 2, <f32>(CHORUS_SIZE / 2));
    this.lfoLeft.freq(speed);
    this.lfoRight.freq(speed * <f32>1.1111);
    this.depth = depth;
    this.mix = mix;
  }
  clear(): void {
    this.lineLeft.clear();
    this.lineRight.clear();
    this.lfoLeft.clear();
    this.lfoRight.clear();
    this.right = 0;
  }
  init(rate: f32): void {
    this.rate = rate;
    this.lfoLeft.init(rate);
    this.lfoRight.init(rate);
    this.lineLeft.clear();
    this.lineRight.clear();
    this.set(20, 0.2, 0.05, 0.5);
    this.right = 0;
  }
  tick(x: f32): f32 {
    const left = this.base * <f32>0.707 * (<f32>1 + this.depth * this.lfoLeft.sine());
    const right = this.base * <f32>0.5 * (<f32>1 - this.depth * this.lfoRight.sine());
    this.lineLeft.write(x);
    this.lineRight.write(x);
    this.right = this.mix * (this.lineRight.read(right) - x) + x;
    return this.mix * (this.lineLeft.read(left) - x) + x;
  }
}

const PITCH_LENGTH: i32 = 5024;

/** Pitch shifter (STK): ratio 2 is an octave up, 0.5 an octave down. */
export class PitchShift extends Effect {
  private step: f32 = 0;
  private delay: f32 = 0;
  private mix: f32 = 0;
  private line: Delay = new Delay(8192);

  set(ratio: f32, mix: f32): void {
    this.step = <f32>1 - ratio;
    if (ratio == 1) this.delay = <f32>(PITCH_LENGTH / 2 + 12);
    this.mix = mix;
  }
  clear(): void {
    this.line.clear();
  }
  init(rate: f32): void {
    this.delay = 0;
    this.clear();
    this.set(1, 0.5);
  }
  tick(x: f32): f32 {
    const length = <f32>PITCH_LENGTH;
    const half = <f32>(PITCH_LENGTH / 2);
    this.delay += this.step;
    while (this.delay >= length) this.delay -= length;
    while (this.delay < 0) this.delay += length;
    let other = this.delay + half;
    if (other >= length) other -= length;
    const fade = <f32>0.5 * (Mathf.cos(<f32><i32>this.delay * (TAU / length)) + 1);
    const fadeOther = <f32>0.5 * (Mathf.cos(<f32><i32>other * (TAU / length)) + 1);
    const early = this.line.tap(<i32>other);
    this.line.write(x);
    const wet = fade * early + fadeOther * this.line.read(this.delay);
    return this.mix * wet + (<f32>1 - this.mix) * x;
  }
}

/** Soft clipping: amount 0 changes nothing, 1 is heavy. */
export function drive(x: f32, amount: f32): f32 {
  const gain = <f32>1 + amount * amount * 30;
  return gain * x / (<f32>1 + (gain - 1) * Mathf.abs(x));
}

/** The same as an effect, for a Chain. */
export class Drive extends Effect {
  constructor(public amount: f32 = 0) {
    super();
  }
  tick(x: f32): f32 {
    return drive(x, this.amount);
  }
}

/** Threshold in dB, ratio like 4 (to 1), attack and release in seconds. gain is what it applies. */
export class Compressor extends Effect {
  private rate: f32 = 0;
  private threshold: f32 = 0;
  private ratio: f32 = 0;
  private attack: f32 = 0;
  private release: f32 = 0;
  private level: f32 = 0;
  gain: f32 = 0;

  set(threshold: f32, ratio: f32, attack: f32, release: f32): void {
    this.threshold = threshold;
    this.ratio = ratio;
    this.attack = Mathf.exp(<f32>-1 / Mathf.max(1, attack * this.rate));
    this.release = Mathf.exp(<f32>-1 / Mathf.max(1, release * this.rate));
  }
  clear(): void {
    this.level = 0;
    this.gain = 1;
  }
  init(rate: f32): void {
    this.rate = rate;
    this.set(-18, 4, 0.005, 0.1);
    this.clear();
  }
  /** sidechain: what it listens to, the signal itself or another one. */
  key(x: f32, sidechain: f32): f32 {
    const input = Mathf.abs(sidechain);
    const keep = input > this.level ? this.attack : this.release;
    this.level = keep * this.level + (<f32>1 - keep) * input;
    const over = <f32>20 * Mathf.log10(this.level + <f32>1e-9) - this.threshold;
    this.gain = over > 0 ? db(over * (<f32>1 / this.ratio - 1)) : <f32>1;
    return x * this.gain;
  }
  tick(x: f32): f32 {
    return this.key(x, x);
  }
}

function isPrime(n: i32): bool {
  if (n % 2 == 0) return n == 2;
  for (let i = 3; i * i <= n; i += 2) if (n % i == 0) return false;
  return true;
}
// A line length for this sample rate: STK takes the next odd prime.
function primeLength(length: i32, scale: f32, most: i32): i32 {
  let n = <i32>Mathf.floor(scale * <f32>length);
  if (n % 2 == 0) ++n;
  while (!isPrime(n)) n += 2;
  return n < most ? n : most;
}
// One allpass of the Schroeder reverbs.
function allpass(line: Delay, length: i32, x: f32): f32 {
  const delayed = line.tap(length);
  const fed = <f32>0.7 * delayed + x;
  line.write(fed);
  return -(<f32>0.7 * fed) + delayed;
}
function combGain(length: i32, t60: f32, rate: f32): f32 {
  return Mathf.pow(10, <f32>-3 * <f32>length / (t60 * rate));
}
function lines(count: i32, size: i32): StaticArray<Delay> {
  const made = new StaticArray<Delay>(count);
  for (let i = 0; i < count; ++i) made[i] = new Delay(size);
  return made;
}
function clearAll(all: StaticArray<Delay>): void {
  for (let i = 0; i < all.length; ++i) all[i].clear();
}

/** PRCRev (Perry R. Cook): the cheapest reverb. t60: seconds until the tail is 60 dB down. */
export class PrcRev extends Effect {
  private rate: f32 = 0;
  private mix: f32 = 0;
  right: f32 = 0;
  private length: StaticArray<i32> = new StaticArray<i32>(4);
  private comb: StaticArray<f32> = new StaticArray<f32>(2);
  private allpasses: StaticArray<Delay> = lines(2, 4096);
  private combs: StaticArray<Delay> = lines(2, 10240);

  set(t60: f32, mix: f32): void {
    for (let i = 0; i < 2; ++i) this.comb[i] = combGain(this.length[i + 2], t60, this.rate);
    this.mix = mix;
  }
  clear(): void {
    clearAll(this.allpasses);
    clearAll(this.combs);
    this.right = 0;
  }
  init(rate: f32): void {
    const lengths: StaticArray<i32> = [341, 613, 1557, 2137];
    this.rate = rate;
    for (let i = 0; i < 4; ++i) {
      const most = i < 2 ? 4094 : 10238;
      this.length[i] = rate == 44100 ? lengths[i] : primeLength(lengths[i], rate / <f32>44100, most);
    }
    this.clear();
    this.set(1, 0.3);
  }
  tick(x: f32): f32 {
    const a = allpass(unchecked(this.allpasses[0]), unchecked(this.length[0]), x);
    const b = allpass(unchecked(this.allpasses[1]), unchecked(this.length[1]), a);
    let left: f32 = 0;
    for (let i = 0; i < 2; ++i) {
      const line = unchecked(this.combs[i]);
      const n = unchecked(this.length[i + 2]);
      line.write(b + unchecked(this.comb[i]) * line.tap(n));
      const out = this.mix * line.tap(n) + (<f32>1 - this.mix) * x;
      if (i == 0) left = out;
      else this.right = out;
    }
    return left;
  }
}

/** JCRev (John Chowning): three allpasses, four damped combs. */
export class JcRev extends Effect {
  private rate: f32 = 0;
  private mix: f32 = 0;
  right: f32 = 0;
  private length: StaticArray<i32> = new StaticArray<i32>(9);
  private comb: StaticArray<f32> = new StaticArray<f32>(4);
  private damp: StaticArray<f32> = new StaticArray<f32>(4);
  private combs: StaticArray<Delay> = lines(4, 8192);
  private allpasses: StaticArray<Delay> = lines(3, 2048);
  private outs: StaticArray<Delay> = lines(2, 1024);

  set(t60: f32, mix: f32): void {
    for (let i = 0; i < 4; ++i) this.comb[i] = combGain(this.length[i], t60, this.rate);
    this.mix = mix;
  }
  clear(): void {
    clearAll(this.combs);
    clearAll(this.allpasses);
    clearAll(this.outs);
    this.damp.fill(0);
    this.right = 0;
  }
  init(rate: f32): void {
    const lengths: StaticArray<i32> = [1116, 1356, 1422, 1617, 225, 341, 441, 211, 179];
    this.rate = rate;
    for (let i = 0; i < 9; ++i) {
      const size = i < 4 ? 8192 : i < 7 ? 2048 : 1024;
      this.length[i] = rate == 44100 ? lengths[i] : primeLength(lengths[i], rate / <f32>44100, size - 2);
    }
    this.clear();
    this.set(1, 0.3);
  }
  tick(x: f32): f32 {
    let a = x;
    for (let i = 0; i < 3; ++i) a = allpass(unchecked(this.allpasses[i]), unchecked(this.length[i + 4]), a);
    let sum: f32 = 0;
    for (let i = 0; i < 4; ++i) {
      // The damping: a one pole lowpass with its pole at 0.2.
      const line = unchecked(this.combs[i]);
      const damped = <f32>0.8 * (unchecked(this.comb[i]) * line.tap(unchecked(this.length[i])))
        + <f32>0.2 * unchecked(this.damp[i]);
      unchecked(this.damp[i] = damped);
      const fed = a + damped;
      line.write(fed);
      sum += fed;
    }
    const left = unchecked(this.outs[0]);
    const right = unchecked(this.outs[1]);
    left.write(sum);
    right.write(sum);
    const dry = (<f32>1 - this.mix) * x;
    this.right = <f32>0.7 * (this.mix * right.tap(unchecked(this.length[8])) + dry);
    return <f32>0.7 * (this.mix * left.tap(unchecked(this.length[7])) + dry);
  }
}

/** NRev: six combs, then allpasses. Denser than the two above. */
export class NRev extends Effect {
  private rate: f32 = 0;
  private mix: f32 = 0;
  private lowpass: f32 = 0;
  right: f32 = 0;
  private length: StaticArray<i32> = new StaticArray<i32>(14);
  private comb: StaticArray<f32> = new StaticArray<f32>(6);
  private combs: StaticArray<Delay> = lines(6, 18432);
  private allpasses: StaticArray<Delay> = lines(8, 4096);

  set(t60: f32, mix: f32): void {
    for (let i = 0; i < 6; ++i) this.comb[i] = combGain(this.length[i], t60, this.rate);
    this.mix = mix;
  }
  clear(): void {
    clearAll(this.combs);
    clearAll(this.allpasses);
    this.lowpass = 0;
    this.right = 0;
  }
  init(rate: f32): void {
    const lengths: StaticArray<i32> = [1433, 1601, 1867, 2053, 2251, 2399, 347, 113, 37, 59, 53, 43, 37, 29];
    this.rate = rate;
    for (let i = 0; i < 14; ++i) {
      const size = i < 6 ? 18432 : 4096;
      this.length[i] = primeLength(lengths[i], rate / <f32>25641, size - 2);
    }
    this.clear();
    this.set(1, 0.3);
  }
  private pass(i: i32, x: f32): f32 {
    return allpass(unchecked(this.allpasses[i]), unchecked(this.length[i + 6]), x);
  }
  tick(x: f32): f32 {
    let sum: f32 = 0;
    for (let i = 0; i < 6; ++i) {
      const line = unchecked(this.combs[i]);
      const n = unchecked(this.length[i]);
      line.write(x + unchecked(this.comb[i]) * line.tap(n));
      sum += line.tap(n);
    }
    for (let i = 0; i < 3; ++i) sum = this.pass(i, sum);
    this.lowpass = <f32>0.7 * this.lowpass + <f32>0.3 * sum;
    const a = this.pass(3, this.lowpass);
    const left = this.pass(4, a);
    const right = this.pass(5, a);
    const dry = (<f32>1 - this.mix) * x;
    this.right = this.mix * right + dry;
    return this.mix * left + dry;
  }
}

/** Freeverb (Jezar at Dreampoint, public domain), as in STK. room, damp and mix 0..1. */
export class Freeverb extends Effect {
  private room: f32 = 0;
  private damp: f32 = 0;
  private dry: f32 = 0;
  private wet: f32 = 0;
  right: f32 = 0;
  private length: StaticArray<i32> = new StaticArray<i32>(24);
  private low: StaticArray<f32> = new StaticArray<f32>(16);
  private combs: StaticArray<Delay> = lines(16, 8192);
  private allpasses: StaticArray<Delay> = lines(8, 4096);

  set(room: f32, damp: f32, mix: f32): void {
    let wet = <f32>3 * mix;
    let dry = <f32>2 * (<f32>1 - mix);
    wet /= wet + dry;
    dry /= wet + dry;
    this.wet = wet;
    this.dry = dry;
    this.room = room * <f32>0.28 + <f32>0.7;
    this.damp = damp * <f32>0.4;
  }
  clear(): void {
    clearAll(this.combs);
    clearAll(this.allpasses);
    this.low.fill(0);
    this.right = 0;
  }
  init(rate: f32): void {
    const combLengths: StaticArray<i32> = [1617, 1557, 1491, 1422, 1356, 1277, 1188, 1116];
    const allpassLengths: StaticArray<i32> = [225, 556, 441, 341];
    const scale = rate / <f32>44100;
    for (let i = 0; i < 24; ++i) {
      const comb = i < 16;
      const size = comb ? 8192 : 4096;
      const base = comb ? combLengths[i % 8] : allpassLengths[i % 4];
      const spread = (comb && i >= 8) || i >= 20 ? 23 : 0;
      const n = <i32>Mathf.floor(scale * <f32>base) + spread;
      this.length[i] = n < size - 2 ? n : size - 2;
    }
    this.clear();
    this.set(0.75, 0.25, 0.3);
  }
  tick(x: f32): f32 {
    const input = (x + x) * <f32>0.015;
    let left: f32 = 0;
    let right: f32 = 0;
    for (let i = 0; i < 16; ++i) {
      const line = unchecked(this.combs[i]);
      const low = (<f32>1 - this.damp) * line.tap(unchecked(this.length[i]) - 1) + this.damp * unchecked(this.low[i]);
      unchecked(this.low[i] = low);
      const fed = input + this.room * low;
      line.write(fed);
      if (i < 8) left += fed;
      else right += fed;
    }
    for (let i = 0; i < 8; ++i) {
      const line = unchecked(this.allpasses[i]);
      const delayed = line.tap(unchecked(this.length[i + 16]) - 1);
      const fed = (i < 4 ? left : right) + <f32>0.5 * delayed;
      line.write(fed);
      if (i < 4) left = -fed + <f32>1.5 * delayed;
      else right = -fed + <f32>1.5 * delayed;
    }
    this.right = right * this.wet + x * this.dry;
    return left * this.wet + x * this.dry;
  }
}

const PLUCK_SIZE: i32 = 8192;

/** Plucked string (Karplus-Strong, STK), down to 40 Hz. */
export class Pluck {
  private rate: f32 = 0;
  private gain: f32 = 0;
  private coeff: f32 = 0;
  private apOut: f32 = 0;
  private zero: f32 = 0;
  private lag: i32 = 0;
  private noise: Noise = new Noise();
  private line: Delay = new Delay(PLUCK_SIZE);

  clear(): void {
    this.line.clear();
    this.apOut = 0;
    this.zero = 0;
  }
  init(rate: f32): void {
    this.rate = rate;
    this.gain = 0;
    this.coeff = 0;
    this.lag = 1;
    this.noise.init();
    this.clear();
  }
  // An allpass interpolated delay of lag samples plus a fraction.
  private vibrate(x: f32): f32 {
    this.line.write(x);
    this.apOut = this.coeff * (this.line.tap(this.lag) - this.apOut) + this.line.tap(this.lag + 1);
    return this.apOut;
  }
  noteOn(hz: f32, velocity: f32): void {
    // The loop is the line, the filter (half a sample) and one sample of feedback.
    const length = clamp(this.rate / hz - <f32>1.5, 1.5, <f32>(PLUCK_SIZE - 4));
    this.lag = <i32>(length - <f32>0.5);
    const frac = length - <f32>this.lag;
    this.coeff = (<f32>1 - frac) / (<f32>1 + frac);
    this.gain = <f32>0.995 + hz * <f32>0.000005;
    if (this.gain >= 1) this.gain = 0.99999;
    const pole = <f32>0.999 - velocity * <f32>0.15;
    let pick: f32 = 0;
    for (let i = 0; <f32>i < length; ++i) { // one period of filtered noise
      pick = (<f32>1 - pole) * (velocity * <f32>0.5 * this.noise.tick()) + pole * pick;
      this.vibrate(<f32>0.6 * this.apOut + pick);
    }
  }
  noteOff(): void {
    this.gain = 0.5;
  }
  tick(): f32 {
    const input = this.apOut * this.gain;
    const filtered = <f32>0.5 * input + <f32>0.5 * this.zero;
    this.zero = input;
    return <f32>3 * this.vibrate(filtered);
  }
}

const CLARINET_SIZE: i32 = 4096;

/** Clarinet (STK): a reed and a tube. */
export class Clarinet {
  private rate: f32 = 0;
  private length: f32 = 0;
  private value: f32 = 0;
  private target: f32 = 0;
  private speed: f32 = 0;
  private outGain: f32 = 0;
  private zero: f32 = 0;
  private last: f32 = 0;
  private noise: Noise = new Noise();
  private vibrato: Osc = new Osc();
  private bore: Delay = new Delay(CLARINET_SIZE);

  clear(): void {
    this.bore.clear();
    this.vibrato.clear();
    this.value = 0;
    this.target = 0;
    this.zero = 0;
    this.last = 0;
  }
  init(rate: f32): void {
    this.rate = rate;
    this.length = 100;
    this.speed = 0.001;
    this.outGain = 1;
    this.noise.init();
    this.vibrato.init(rate);
    this.vibrato.freq(5.735);
    this.clear();
  }
  noteOn(hz: f32, velocity: f32): void {
    this.length = clamp(this.rate / hz * <f32>0.5 - <f32>0.5 - 1, 1, <f32>(CLARINET_SIZE - 3));
    this.target = <f32>0.55 + velocity * <f32>0.3;
    this.speed = velocity * <f32>0.005;
    this.outGain = velocity + <f32>0.001;
  }
  noteOff(): void {
    this.target = 0;
    this.speed = 0.005;
  }
  tick(): f32 {
    this.value = this.value < this.target
      ? Mathf.min(this.value + this.speed, this.target)
      : Mathf.max(this.value - this.speed, this.target);
    let breath = this.value;
    breath += breath * <f32>0.2 * this.noise.tick();
    breath += breath * <f32>0.1 * this.vibrato.sine();
    const back = <f32>0.5 * this.last + <f32>0.5 * this.zero;
    this.zero = this.last;
    const difference = <f32>-0.95 * back - breath;
    const reed = clamp(<f32>0.7 - <f32>0.3 * difference, -1, 1);
    this.bore.write(breath + difference * reed);
    this.last = this.bore.read(this.length);
    return this.last * this.outGain;
  }
}

const FLUTE_SIZE: i32 = 8192;

/** Flute (STK): a jet of air and a tube, down to 40 Hz. It plays a little sharp. */
export class Flute {
  private rate: f32 = 0;
  private boreLength: f32 = 0;
  private jetLength: f32 = 0;
  private pole: f32 = 0;
  private lowpass: f32 = 0;
  private dcIn: f32 = 0;
  private dcOut: f32 = 0;
  private last: f32 = 0;
  private value: f32 = 0;
  private target: f32 = 0;
  private attack: f32 = 0;
  private decayStep: f32 = 0;
  private release: f32 = 0;
  private pressure: f32 = 0;
  private outGain: f32 = 0;
  private stage: i32 = 0;
  private noise: Noise = new Noise();
  private vibrato: Osc = new Osc();
  private bore: Delay = new Delay(FLUTE_SIZE);
  private jet: Delay = new Delay(FLUTE_SIZE);

  clear(): void {
    this.bore.clear();
    this.jet.clear();
    this.vibrato.clear();
    this.lowpass = 0;
    this.dcIn = 0;
    this.dcOut = 0;
    this.last = 0;
    this.value = 0;
    this.target = 0;
    this.stage = 0;
  }
  init(rate: f32): void {
    this.rate = rate;
    this.boreLength = 100;
    this.jetLength = 32;
    this.pole = <f32>0.7 - <f32>0.1 * <f32>22050 / rate;
    this.attack = 0.001;
    this.decayStep = <f32>0.2 / (<f32>0.01 * rate);
    this.release = 0.001;
    this.pressure = 0;
    this.outGain = 1;
    this.noise.init();
    this.vibrato.init(rate);
    this.vibrato.freq(5.925);
    this.clear();
  }
  noteOn(hz: f32, velocity: f32): void {
    const tube = hz * <f32>0.66666;
    const w = TAU * tube / this.rate;
    const phaseDelay = Mathf.atan2(this.pole * Mathf.sin(w), <f32>1 - this.pole * Mathf.cos(w)) / w;
    this.boreLength = clamp(this.rate / tube - phaseDelay - 1, 1, <f32>(FLUTE_SIZE - 3));
    this.jetLength = this.boreLength * <f32>0.32;
    this.pressure = (<f32>1.1 + velocity * <f32>0.2) / <f32>0.8;
    this.attack = velocity * <f32>0.02;
    this.outGain = velocity + <f32>0.001;
    this.target = 1;
    this.stage = 1;
  }
  noteOff(): void {
    this.release = 0.01;
    this.target = 0;
    this.stage = 4;
  }
  tick(): f32 {
    if (this.stage == 1) {
      this.value += this.attack;
      if (this.value >= this.target) {
        this.value = this.target;
        this.target = 0.8;
        this.stage = 2;
      }
    } else if (this.stage == 2) {
      this.value = Mathf.max(this.value - this.decayStep, this.target);
    } else if (this.stage == 4) {
      this.value -= this.release;
      if (this.value <= 0) {
        this.value = 0;
        this.stage = 0;
      }
    }
    let breath = this.pressure * this.value;
    const noise = <f32>0.15 * this.noise.tick();
    breath += breath * (noise + <f32>0.05 * this.vibrato.sine());
    this.lowpass = (<f32>1 - this.pole) * this.last + this.pole * this.lowpass;
    const reflected = -this.lowpass;
    this.jet.write(breath - <f32>0.5 * reflected);
    const jet = this.jet.read(this.jetLength);
    const table = clamp(jet * (jet * jet - 1), -1, 1);
    this.dcOut = table - this.dcIn + <f32>0.99 * this.dcOut;
    this.dcIn = table;
    this.bore.write(this.dcOut + <f32>0.5 * reflected);
    this.last = this.bore.read(this.boreLength);
    return <f32>0.3 * this.last * this.outGain;
  }
}
