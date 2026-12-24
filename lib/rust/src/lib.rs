//! Klanghafen's building blocks in Rust. The same blocks with the same numbers as
//! lib/c/hafen_lib.h; docs/library.md lists them.
//!
//! ```ignore
//! use hafen_dsp::*;
//! static mut OSC: Osc = Osc::new();            // blocks live in statics: nothing allocates
//! osc.init(sample_rate);                       // in hafen_prepare
//! let x = osc.saw().pipe(&mut filter).pipe(&mut reverb);
//! ```
//!
//! The reverbs, chorus, pitch shifter and instruments are ports of the Synthesis ToolKit (STK)
//! by Perry R. Cook and Gary P. Scavone: lib/LICENSE-STK.txt.

use core::f32::consts::{PI, TAU};

pub fn db(db: f32) -> f32 {
    10f32.powf(db / 20.0)
}
pub fn note_hz(key: f32) -> f32 {
    440.0 * 2f32.powf((key - 69.0) / 12.0)
}

/// Something one sample goes into and one comes out of.
pub trait Effect {
    fn tick(&mut self, x: f32) -> f32;
}

/// `x.pipe(&mut filter).pipe(&mut reverb)`
pub trait Pipe {
    fn pipe<E: Effect>(self, effect: &mut E) -> f32;
}
impl Pipe for f32 {
    fn pipe<E: Effect>(self, effect: &mut E) -> f32 {
        effect.tick(self)
    }
}

macro_rules! effects {
    ($($name:ident),*) => {$(
        impl Effect for $name {
            fn tick(&mut self, x: f32) -> f32 { $name::tick(self, x) }
        }
    )*};
}

/// White noise, -1..1, the same series every time.
pub struct Noise {
    state: u32,
}
impl Noise {
    pub const fn new() -> Self {
        Noise { state: 0 }
    }
    pub fn init(&mut self) {
        self.state = 22222;
    }
    pub fn tick(&mut self) -> f32 {
        self.state = self.state.wrapping_mul(1664525).wrapping_add(1013904223);
        self.state as i32 as f32 / 2147483648.0
    }
}

fn blep(mut t: f32, step: f32) -> f32 {
    if t < step {
        t /= step;
        return t + t - t * t - 1.0;
    }
    if t > 1.0 - step {
        t = (t - 1.0) / step;
        return t * t + t + t + 1.0;
    }
    0.0
}

/// Sine, and saw and square without aliasing (polyBLEP).
pub struct Osc {
    rate: f32,
    phase: f32,
    step: f32,
}
impl Osc {
    pub const fn new() -> Self {
        Osc { rate: 0.0, phase: 0.0, step: 0.0 }
    }
    pub fn init(&mut self, rate: f32) {
        self.rate = rate;
        self.freq(440.0);
        self.clear();
    }
    pub fn freq(&mut self, hz: f32) {
        self.step = hz / self.rate;
    }
    pub fn clear(&mut self) {
        self.phase = 0.0;
    }
    fn advance(&mut self) {
        self.phase += self.step;
        self.phase -= self.phase.floor();
    }
    pub fn sine(&mut self) -> f32 {
        let y = (TAU * self.phase).sin();
        self.advance();
        y
    }
    pub fn saw(&mut self) -> f32 {
        let y = 2.0 * self.phase - 1.0 - blep(self.phase, self.step);
        self.advance();
        y
    }
    pub fn square(&mut self) -> f32 {
        let mut half = self.phase + 0.5;
        half -= half.floor();
        let naive = if self.phase < 0.5 { 1.0 } else { -1.0 };
        let y = naive + blep(self.phase, self.step) - blep(half, self.step);
        self.advance();
        y
    }
    pub fn triangle(&mut self) -> f32 {
        let y = 1.0 - 4.0 * (self.phase - 0.5).abs();
        self.advance();
        y
    }
}

/// Envelope. Times in seconds, sustain 0..1.
pub struct Adsr {
    rate: f32,
    attack: f32,
    decay: f32,
    sustain: f32,
    release: f32,
    value: f32,
    fall: f32,
    stage: i32,
}
impl Adsr {
    pub const fn new() -> Self {
        Adsr { rate: 0.0, attack: 0.0, decay: 0.0, sustain: 0.0, release: 0.0, value: 0.0, fall: 0.0, stage: 0 }
    }
    pub fn init(&mut self, rate: f32) {
        self.rate = rate;
        self.set(0.005, 0.1, 0.7, 0.2);
        self.clear();
    }
    pub fn set(&mut self, attack: f32, decay: f32, sustain: f32, release: f32) {
        self.attack = attack;
        self.decay = decay;
        self.sustain = sustain;
        self.release = release;
    }
    pub fn clear(&mut self) {
        self.value = 0.0;
        self.stage = 0;
    }
    pub fn on(&mut self) {
        self.stage = 1;
    }
    pub fn off(&mut self) {
        if self.stage != 0 {
            self.stage = 4;
            self.fall = self.value / (self.release * self.rate).max(1.0);
        }
    }
    pub fn active(&self) -> bool {
        self.stage != 0
    }
    pub fn tick(&mut self) -> f32 {
        match self.stage {
            1 => {
                self.value += 1.0 / (self.attack * self.rate).max(1.0);
                if self.value >= 1.0 {
                    self.value = 1.0;
                    self.stage = 2;
                }
            }
            2 => {
                self.value -= (1.0 - self.sustain) / (self.decay * self.rate).max(1.0);
                if self.value <= self.sustain {
                    self.value = self.sustain;
                    self.stage = 3;
                }
            }
            3 => self.value = self.sustain,
            4 => {
                self.value -= self.fall;
                if self.value <= 0.0 {
                    self.value = 0.0;
                    self.stage = 0;
                }
            }
            _ => {}
        }
        self.value
    }
}

/// One pole lowpass; `x - lowpass` is a highpass.
pub struct OnePole {
    rate: f32,
    a: f32,
    y: f32,
}
impl OnePole {
    pub const fn new() -> Self {
        OnePole { rate: 0.0, a: 0.0, y: 0.0 }
    }
    pub fn init(&mut self, rate: f32) {
        self.rate = rate;
        self.set(1000.0);
        self.clear();
    }
    pub fn set(&mut self, hz: f32) {
        self.a = (-TAU * hz / self.rate).exp();
    }
    pub fn clear(&mut self) {
        self.y = 0.0;
    }
    pub fn tick(&mut self, x: f32) -> f32 {
        self.y = (1.0 - self.a) * x + self.a * self.y;
        self.y
    }
}

pub struct DcBlock {
    x1: f32,
    y1: f32,
}
impl DcBlock {
    pub const fn new() -> Self {
        DcBlock { x1: 0.0, y1: 0.0 }
    }
    pub fn init(&mut self) {
        self.clear();
    }
    pub fn clear(&mut self) {
        self.x1 = 0.0;
        self.y1 = 0.0;
    }
    pub fn tick(&mut self, x: f32) -> f32 {
        self.y1 = x - self.x1 + 0.995 * self.y1;
        self.x1 = x;
        self.y1
    }
}

#[derive(Clone, Copy, PartialEq)]
pub enum Kind {
    Lowpass,
    Highpass,
    Bandpass,
    Notch,
    Peak,
    Lowshelf,
    Highshelf,
}

/// Biquad, with the formulas of Robert Bristow-Johnson's audio EQ cookbook.
pub struct Biquad {
    rate: f32,
    b0: f32,
    b1: f32,
    b2: f32,
    a1: f32,
    a2: f32,
    x1: f32,
    x2: f32,
    y1: f32,
    y2: f32,
}
impl Biquad {
    pub const fn new() -> Self {
        Biquad { rate: 0.0, b0: 0.0, b1: 0.0, b2: 0.0, a1: 0.0, a2: 0.0, x1: 0.0, x2: 0.0, y1: 0.0, y2: 0.0 }
    }
    pub fn init(&mut self, rate: f32) {
        self.rate = rate;
        self.set(Kind::Lowpass, 1000.0, 0.707, 0.0);
        self.clear();
    }
    /// q: resonance (0.707 is flat); db: boost or cut of Peak and the shelves.
    pub fn set(&mut self, kind: Kind, hz: f32, q: f32, db: f32) {
        let w = TAU * hz.clamp(10.0, self.rate * 0.49) / self.rate;
        let (cw, sw) = (w.cos(), w.sin());
        let alpha = sw / (2.0 * q);
        let a = 10f32.powf(db / 40.0);
        let s = 2.0 * a.sqrt() * alpha;
        let (mut a0, mut a1, mut a2) = (1.0 + alpha, -2.0 * cw, 1.0 - alpha);
        let (b0, b1, b2);
        match kind {
            Kind::Lowpass => {
                b0 = (1.0 - cw) / 2.0;
                b1 = 1.0 - cw;
                b2 = b0;
            }
            Kind::Highpass => {
                b0 = (1.0 + cw) / 2.0;
                b1 = -(1.0 + cw);
                b2 = b0;
            }
            Kind::Bandpass => {
                b0 = alpha;
                b1 = 0.0;
                b2 = -alpha;
            }
            Kind::Notch => {
                b0 = 1.0;
                b1 = -2.0 * cw;
                b2 = 1.0;
            }
            Kind::Peak => {
                b0 = 1.0 + alpha * a;
                b1 = -2.0 * cw;
                b2 = 1.0 - alpha * a;
                a0 = 1.0 + alpha / a;
                a2 = 1.0 - alpha / a;
            }
            Kind::Lowshelf => {
                b0 = a * ((a + 1.0) - (a - 1.0) * cw + s);
                b1 = 2.0 * a * ((a - 1.0) - (a + 1.0) * cw);
                b2 = a * ((a + 1.0) - (a - 1.0) * cw - s);
                a0 = (a + 1.0) + (a - 1.0) * cw + s;
                a1 = -2.0 * ((a - 1.0) + (a + 1.0) * cw);
                a2 = (a + 1.0) + (a - 1.0) * cw - s;
            }
            Kind::Highshelf => {
                b0 = a * ((a + 1.0) + (a - 1.0) * cw + s);
                b1 = -2.0 * a * ((a - 1.0) + (a + 1.0) * cw);
                b2 = a * ((a + 1.0) + (a - 1.0) * cw - s);
                a0 = (a + 1.0) - (a - 1.0) * cw + s;
                a1 = 2.0 * ((a - 1.0) - (a + 1.0) * cw);
                a2 = (a + 1.0) - (a - 1.0) * cw - s;
            }
        }
        self.b0 = b0 / a0;
        self.b1 = b1 / a0;
        self.b2 = b2 / a0;
        self.a1 = a1 / a0;
        self.a2 = a2 / a0;
    }
    pub fn clear(&mut self) {
        self.x1 = 0.0;
        self.x2 = 0.0;
        self.y1 = 0.0;
        self.y2 = 0.0;
    }
    pub fn tick(&mut self, x: f32) -> f32 {
        let y = self.b0 * x + self.b1 * self.x1 + self.b2 * self.x2 - self.a1 * self.y1 - self.a2 * self.y2;
        self.x2 = self.x1;
        self.x1 = x;
        self.y2 = self.y1;
        self.y1 = y;
        y
    }
}

/// State variable filter (Andrew Simper): safe to sweep fast. tick returns the lowpass.
pub struct Svf {
    rate: f32,
    k: f32,
    a1: f32,
    a2: f32,
    a3: f32,
    ic1: f32,
    ic2: f32,
    pub low: f32,
    pub band: f32,
    pub high: f32,
}
impl Svf {
    pub const fn new() -> Self {
        Svf { rate: 0.0, k: 0.0, a1: 0.0, a2: 0.0, a3: 0.0, ic1: 0.0, ic2: 0.0, low: 0.0, band: 0.0, high: 0.0 }
    }
    pub fn init(&mut self, rate: f32) {
        self.rate = rate;
        self.set(1000.0, 0.707);
        self.clear();
    }
    pub fn set(&mut self, hz: f32, q: f32) {
        let g = (PI * hz.clamp(10.0, self.rate * 0.49) / self.rate).tan();
        self.k = 1.0 / q;
        self.a1 = 1.0 / (1.0 + g * (g + self.k));
        self.a2 = g * self.a1;
        self.a3 = g * self.a2;
    }
    pub fn clear(&mut self) {
        self.ic1 = 0.0;
        self.ic2 = 0.0;
        self.low = 0.0;
        self.band = 0.0;
        self.high = 0.0;
    }
    pub fn tick(&mut self, x: f32) -> f32 {
        let v3 = x - self.ic2;
        let v1 = self.a1 * self.ic1 + self.a2 * v3;
        let v2 = self.ic2 + self.a2 * self.ic1 + self.a3 * v3;
        self.ic1 = 2.0 * v1 - self.ic1;
        self.ic2 = 2.0 * v2 - self.ic2;
        self.low = v2;
        self.band = v1;
        self.high = x - self.k * v1 - v2;
        v2
    }
}

/// Moog style ladder, 24 dB an octave (Stilson and Smith). Resonance 0..1 (near 1 it sings by
/// itself), drive 1 and up pushes the input into tanh.
pub struct Ladder {
    rate: f32,
    p: f32,
    k: f32,
    r: f32,
    drive: f32,
    scale: f32,
    prev: f32,
    oldx: f32,
    y: [f32; 4],
    old: [f32; 3],
}
impl Ladder {
    pub const fn new() -> Self {
        Ladder { rate: 0.0, p: 0.0, k: 0.0, r: 0.0, drive: 0.0, scale: 0.0, prev: 0.0, oldx: 0.0, y: [0.0; 4], old: [0.0; 3] }
    }
    pub fn init(&mut self, rate: f32) {
        self.rate = rate;
        self.set(1000.0, 0.3, 1.0);
        self.clear();
    }
    pub fn set(&mut self, hz: f32, resonance: f32, drive: f32) {
        let twice = self.rate * 2.0; // it runs at twice the rate
        let w = 2.0 * hz.clamp(20.0, twice * 0.45) / twice;
        self.p = w * (1.8 - 0.8 * w);
        self.k = 2.0 * self.p - 1.0;
        let t = (1.0 - self.p) * 1.386249;
        let t2 = 12.0 + t * t;
        self.r = resonance * (t2 + 6.0 * t) / (t2 - 6.0 * t);
        self.drive = drive.max(0.001);
        self.scale = 1.0 / self.drive.tanh();
    }
    pub fn clear(&mut self) {
        self.prev = 0.0;
        self.oldx = 0.0;
        self.y = [0.0; 4];
        self.old = [0.0; 3];
    }
    pub fn tick(&mut self, x: f32) -> f32 {
        let driven = (self.drive * x).tanh() * self.scale;
        let mut sum = 0.0;
        for half in 1..=2 {
            let input = self.prev + (driven - self.prev) * 0.5 * half as f32 - self.r * self.y[3];
            self.y[0] = input * self.p + self.oldx * self.p - self.k * self.y[0];
            for i in 1..4 {
                self.y[i] = self.y[i - 1] * self.p + self.old[i - 1] * self.p - self.k * self.y[i];
            }
            self.y[3] -= self.y[3] * self.y[3] * self.y[3] / 6.0;
            self.oldx = input;
            self.old = [self.y[0], self.y[1], self.y[2]];
            sum += self.y[3];
        }
        self.prev = driven;
        if !(sum.abs() < 1000.0) {
            self.clear(); // it ran away
            return 0.0;
        }
        sum * 0.5
    }
}

/// A delay line of N samples.
pub struct Delay<const N: usize> {
    data: [f32; N],
    at: usize,
}
impl<const N: usize> Delay<N> {
    pub const fn new() -> Self {
        Delay { data: [0.0; N], at: 0 }
    }
    pub fn init(&mut self) {
        self.clear();
    }
    pub fn clear(&mut self) {
        self.data.fill(0.0);
        self.at = 0;
    }
    pub fn write(&mut self, x: f32) {
        self.data[self.at] = x;
        self.at = if self.at + 1 == N { 0 } else { self.at + 1 };
    }
    /// The sample written n writes before the last one; 0 is the last. n below N.
    pub fn tap(&self, n: usize) -> f32 {
        let i = self.at as isize - 1 - n as isize;
        self.data[if i < 0 { (i + N as isize) as usize } else { i as usize }]
    }
    /// The same between two samples.
    pub fn read(&self, n: f32) -> f32 {
        let i = n as usize;
        let frac = n - i as f32;
        self.tap(i) * (1.0 - frac) + self.tap(i + 1) * frac
    }
}

const ECHO_SIZE: usize = 262144;

/// Echo, up to 5 seconds at 48 kHz. Time in seconds, feedback and mix 0..1.
pub struct Echo {
    rate: f32,
    time: f32,
    feedback: f32,
    mix: f32,
    line: Delay<ECHO_SIZE>,
}
impl Echo {
    pub const fn new() -> Self {
        Echo { rate: 0.0, time: 0.0, feedback: 0.0, mix: 0.0, line: Delay::new() }
    }
    pub fn init(&mut self, rate: f32) {
        self.rate = rate;
        self.clear();
        self.set(0.3, 0.35, 0.3);
    }
    pub fn set(&mut self, time: f32, feedback: f32, mix: f32) {
        self.time = (time * self.rate).clamp(1.0, (ECHO_SIZE - 2) as f32);
        self.feedback = feedback;
        self.mix = mix;
    }
    pub fn clear(&mut self) {
        self.line.clear();
    }
    pub fn tick(&mut self, x: f32) -> f32 {
        let wet = self.line.read(self.time - 1.0);
        self.line.write(x + wet * self.feedback);
        x + (wet - x) * self.mix
    }
}

const CHORUS_SIZE: usize = 16384;

/// Chorus (STK). Delay in milliseconds (up to 50), sweep speed in Hz, depth and mix 0..1.
pub struct Chorus {
    rate: f32,
    base: f32,
    depth: f32,
    mix: f32,
    pub right: f32,
    lfo: [Osc; 2],
    line: [Delay<CHORUS_SIZE>; 2],
}
impl Chorus {
    pub const fn new() -> Self {
        Chorus {
            rate: 0.0,
            base: 0.0,
            depth: 0.0,
            mix: 0.0,
            right: 0.0,
            lfo: [Osc::new(), Osc::new()],
            line: [Delay::new(), Delay::new()],
        }
    }
    pub fn init(&mut self, rate: f32) {
        self.rate = rate;
        for i in 0..2 {
            self.lfo[i].init(rate);
            self.line[i].clear();
        }
        self.set(20.0, 0.2, 0.05, 0.5);
        self.right = 0.0;
    }
    pub fn set(&mut self, delay_ms: f32, speed: f32, depth: f32, mix: f32) {
        self.base = (delay_ms * 0.001 * self.rate).clamp(2.0, (CHORUS_SIZE / 2) as f32);
        self.lfo[0].freq(speed);
        self.lfo[1].freq(speed * 1.1111);
        self.depth = depth;
        self.mix = mix;
    }
    pub fn clear(&mut self) {
        for i in 0..2 {
            self.line[i].clear();
            self.lfo[i].clear();
        }
        self.right = 0.0;
    }
    pub fn tick(&mut self, x: f32) -> f32 {
        let left = self.base * 0.707 * (1.0 + self.depth * self.lfo[0].sine());
        let right = self.base * 0.5 * (1.0 - self.depth * self.lfo[1].sine());
        self.line[0].write(x);
        self.line[1].write(x);
        self.right = self.mix * (self.line[1].read(right) - x) + x;
        self.mix * (self.line[0].read(left) - x) + x
    }
}

const PITCH_LENGTH: usize = 5024;

/// Pitch shifter (STK): ratio 2 is an octave up, 0.5 an octave down.
pub struct PitchShift {
    step: f32,
    delay: f32,
    mix: f32,
    line: Delay<8192>,
}
impl PitchShift {
    pub const fn new() -> Self {
        PitchShift { step: 0.0, delay: 0.0, mix: 0.0, line: Delay::new() }
    }
    pub fn init(&mut self, _rate: f32) {
        self.delay = 0.0;
        self.clear();
        self.set(1.0, 0.5);
    }
    pub fn set(&mut self, ratio: f32, mix: f32) {
        self.step = 1.0 - ratio;
        if ratio == 1.0 {
            self.delay = (PITCH_LENGTH / 2 + 12) as f32;
        }
        self.mix = mix;
    }
    pub fn clear(&mut self) {
        self.line.clear();
    }
    pub fn tick(&mut self, x: f32) -> f32 {
        let (length, half) = (PITCH_LENGTH as f32, (PITCH_LENGTH / 2) as f32);
        self.delay += self.step;
        while self.delay >= length {
            self.delay -= length;
        }
        while self.delay < 0.0 {
            self.delay += length;
        }
        let mut other = self.delay + half;
        if other >= length {
            other -= length;
        }
        let fade = 0.5 * (((self.delay as i32) as f32 * (TAU / length)).cos() + 1.0);
        let fade_other = 0.5 * (((other as i32) as f32 * (TAU / length)).cos() + 1.0);
        let tap = self.line.tap(other as usize);
        self.line.write(x);
        let wet = fade * tap + fade_other * self.line.read(self.delay);
        self.mix * wet + (1.0 - self.mix) * x
    }
}

/// Soft clipping: amount 0 changes nothing, 1 is heavy.
pub fn drive(x: f32, amount: f32) -> f32 {
    let gain = 1.0 + amount * amount * 30.0;
    gain * x / (1.0 + (gain - 1.0) * x.abs())
}

/// The same as an effect: `x.pipe(&mut Drive(0.5))`.
pub struct Drive(pub f32);
impl Effect for Drive {
    fn tick(&mut self, x: f32) -> f32 {
        drive(x, self.0)
    }
}

/// Threshold in dB, ratio like 4 (to 1), attack and release in seconds. gain is what it applies.
pub struct Compressor {
    rate: f32,
    threshold: f32,
    ratio: f32,
    attack: f32,
    release: f32,
    level: f32,
    pub gain: f32,
}
impl Compressor {
    pub const fn new() -> Self {
        Compressor { rate: 0.0, threshold: 0.0, ratio: 0.0, attack: 0.0, release: 0.0, level: 0.0, gain: 0.0 }
    }
    pub fn init(&mut self, rate: f32) {
        self.rate = rate;
        self.set(-18.0, 4.0, 0.005, 0.1);
        self.clear();
    }
    pub fn set(&mut self, threshold: f32, ratio: f32, attack: f32, release: f32) {
        self.threshold = threshold;
        self.ratio = ratio;
        self.attack = (-1.0 / (attack * self.rate).max(1.0)).exp();
        self.release = (-1.0 / (release * self.rate).max(1.0)).exp();
    }
    pub fn clear(&mut self) {
        self.level = 0.0;
        self.gain = 1.0;
    }
    /// key: what it listens to, the signal itself or a sidechain.
    pub fn key(&mut self, x: f32, key: f32) -> f32 {
        let input = key.abs();
        let keep = if input > self.level { self.attack } else { self.release };
        self.level = keep * self.level + (1.0 - keep) * input;
        let over = 20.0 * (self.level + 1e-9).log10() - self.threshold;
        self.gain = if over > 0.0 { db(over * (1.0 / self.ratio - 1.0)) } else { 1.0 };
        x * self.gain
    }
    pub fn tick(&mut self, x: f32) -> f32 {
        self.key(x, x)
    }
}

fn is_prime(n: usize) -> bool {
    if n % 2 == 0 {
        return n == 2;
    }
    let mut i = 3;
    while i * i <= n {
        if n % i == 0 {
            return false;
        }
        i += 2;
    }
    true
}
/// A line length for this sample rate: STK takes the next odd prime.
fn prime_length(length: usize, scale: f32, most: usize) -> usize {
    let mut n = (scale * length as f32).floor() as usize;
    if n % 2 == 0 {
        n += 1;
    }
    while !is_prime(n) {
        n += 2;
    }
    n.min(most)
}
/// One allpass of the Schroeder reverbs.
fn allpass<const N: usize>(line: &mut Delay<N>, length: usize, x: f32) -> f32 {
    let delayed = line.tap(length);
    let fed = 0.7 * delayed + x;
    line.write(fed);
    -(0.7 * fed) + delayed
}
fn decay(length: usize, t60: f32, rate: f32) -> f32 {
    10f32.powf(-3.0 * length as f32 / (t60 * rate))
}

/// PRCRev (Perry R. Cook): the cheapest reverb. t60: seconds until the tail is 60 dB down.
pub struct PrcRev {
    rate: f32,
    mix: f32,
    pub right: f32,
    length: [usize; 4],
    comb: [f32; 2],
    allpasses: [Delay<4096>; 2],
    combs: [Delay<10240>; 2],
}
impl PrcRev {
    pub const fn new() -> Self {
        PrcRev {
            rate: 0.0,
            mix: 0.0,
            right: 0.0,
            length: [0; 4],
            comb: [0.0; 2],
            allpasses: [Delay::new(), Delay::new()],
            combs: [Delay::new(), Delay::new()],
        }
    }
    pub fn init(&mut self, rate: f32) {
        const LENGTHS: [usize; 4] = [341, 613, 1557, 2137];
        self.rate = rate;
        for i in 0..4 {
            let most = if i < 2 { 4094 } else { 10238 };
            self.length[i] =
                if rate == 44100.0 { LENGTHS[i] } else { prime_length(LENGTHS[i], rate / 44100.0, most) };
        }
        self.clear();
        self.set(1.0, 0.3);
    }
    pub fn set(&mut self, t60: f32, mix: f32) {
        for i in 0..2 {
            self.comb[i] = decay(self.length[i + 2], t60, self.rate);
        }
        self.mix = mix;
    }
    pub fn clear(&mut self) {
        for i in 0..2 {
            self.allpasses[i].clear();
            self.combs[i].clear();
        }
        self.right = 0.0;
    }
    pub fn tick(&mut self, x: f32) -> f32 {
        let a = allpass(&mut self.allpasses[0], self.length[0], x);
        let b = allpass(&mut self.allpasses[1], self.length[1], a);
        let mut out = [0.0; 2];
        for i in 0..2 {
            let length = self.length[i + 2];
            let line = &mut self.combs[i];
            line.write(b + self.comb[i] * line.tap(length));
            out[i] = self.mix * line.tap(length) + (1.0 - self.mix) * x;
        }
        self.right = out[1];
        out[0]
    }
}

/// JCRev (John Chowning): three allpasses, four damped combs.
pub struct JcRev {
    rate: f32,
    mix: f32,
    pub right: f32,
    length: [usize; 9],
    comb: [f32; 4],
    damp: [f32; 4],
    combs: [Delay<8192>; 4],
    allpasses: [Delay<2048>; 3],
    outs: [Delay<1024>; 2],
}
impl JcRev {
    pub const fn new() -> Self {
        JcRev {
            rate: 0.0,
            mix: 0.0,
            right: 0.0,
            length: [0; 9],
            comb: [0.0; 4],
            damp: [0.0; 4],
            combs: [Delay::new(), Delay::new(), Delay::new(), Delay::new()],
            allpasses: [Delay::new(), Delay::new(), Delay::new()],
            outs: [Delay::new(), Delay::new()],
        }
    }
    pub fn init(&mut self, rate: f32) {
        const LENGTHS: [usize; 9] = [1116, 1356, 1422, 1617, 225, 341, 441, 211, 179];
        self.rate = rate;
        for i in 0..9 {
            let size = if i < 4 { 8192 } else if i < 7 { 2048 } else { 1024 };
            self.length[i] =
                if rate == 44100.0 { LENGTHS[i] } else { prime_length(LENGTHS[i], rate / 44100.0, size - 2) };
        }
        self.clear();
        self.set(1.0, 0.3);
    }
    pub fn set(&mut self, t60: f32, mix: f32) {
        for i in 0..4 {
            self.comb[i] = decay(self.length[i], t60, self.rate);
        }
        self.mix = mix;
    }
    pub fn clear(&mut self) {
        self.combs.iter_mut().for_each(|d| d.clear());
        self.allpasses.iter_mut().for_each(|d| d.clear());
        self.outs.iter_mut().for_each(|d| d.clear());
        self.damp = [0.0; 4];
        self.right = 0.0;
    }
    pub fn tick(&mut self, x: f32) -> f32 {
        let mut a = x;
        for i in 0..3 {
            a = allpass(&mut self.allpasses[i], self.length[i + 4], a);
        }
        let mut sum = 0.0;
        for i in 0..4 {
            // The damping: a one pole lowpass with its pole at 0.2.
            self.damp[i] = 0.8 * (self.comb[i] * self.combs[i].tap(self.length[i])) + 0.2 * self.damp[i];
            let fed = a + self.damp[i];
            self.combs[i].write(fed);
            sum += fed;
        }
        self.outs[0].write(sum);
        self.outs[1].write(sum);
        let dry = (1.0 - self.mix) * x;
        self.right = 0.7 * (self.mix * self.outs[1].tap(self.length[8]) + dry);
        0.7 * (self.mix * self.outs[0].tap(self.length[7]) + dry)
    }
}

/// NRev: six combs, then allpasses. Denser than the two above.
pub struct NRev {
    rate: f32,
    mix: f32,
    pub right: f32,
    lowpass: f32,
    length: [usize; 14],
    comb: [f32; 6],
    combs: [Delay<18432>; 6],
    allpasses: [Delay<4096>; 8],
}
impl NRev {
    pub const fn new() -> Self {
        const C: Delay<18432> = Delay::new();
        const A: Delay<4096> = Delay::new();
        NRev { rate: 0.0, mix: 0.0, right: 0.0, lowpass: 0.0, length: [0; 14], comb: [0.0; 6], combs: [C; 6], allpasses: [A; 8] }
    }
    pub fn init(&mut self, rate: f32) {
        const LENGTHS: [usize; 14] = [1433, 1601, 1867, 2053, 2251, 2399, 347, 113, 37, 59, 53, 43, 37, 29];
        self.rate = rate;
        for i in 0..14 {
            let size = if i < 6 { 18432 } else { 4096 };
            self.length[i] = prime_length(LENGTHS[i], rate / 25641.0, size - 2);
        }
        self.clear();
        self.set(1.0, 0.3);
    }
    pub fn set(&mut self, t60: f32, mix: f32) {
        for i in 0..6 {
            self.comb[i] = decay(self.length[i], t60, self.rate);
        }
        self.mix = mix;
    }
    pub fn clear(&mut self) {
        self.combs.iter_mut().for_each(|d| d.clear());
        self.allpasses.iter_mut().for_each(|d| d.clear());
        self.lowpass = 0.0;
        self.right = 0.0;
    }
    pub fn tick(&mut self, x: f32) -> f32 {
        let mut sum = 0.0;
        for i in 0..6 {
            let line = &mut self.combs[i];
            line.write(x + self.comb[i] * line.tap(self.length[i]));
            sum += line.tap(self.length[i]);
        }
        for i in 0..3 {
            sum = allpass(&mut self.allpasses[i], self.length[i + 6], sum);
        }
        self.lowpass = 0.7 * self.lowpass + 0.3 * sum;
        let a = allpass(&mut self.allpasses[3], self.length[9], self.lowpass);
        let left = allpass(&mut self.allpasses[4], self.length[10], a);
        let right = allpass(&mut self.allpasses[5], self.length[11], a);
        let dry = (1.0 - self.mix) * x;
        self.right = self.mix * right + dry;
        self.mix * left + dry
    }
}

/// Freeverb (Jezar at Dreampoint, public domain), as in STK. room, damp and mix 0..1.
pub struct Freeverb {
    room: f32,
    damp: f32,
    dry: f32,
    wet: f32,
    pub right: f32,
    length: [usize; 24],
    low: [f32; 16],
    combs: [Delay<8192>; 16],
    allpasses: [Delay<4096>; 8],
}
impl Freeverb {
    pub const fn new() -> Self {
        const C: Delay<8192> = Delay::new();
        const A: Delay<4096> = Delay::new();
        Freeverb {
            room: 0.0,
            damp: 0.0,
            dry: 0.0,
            wet: 0.0,
            right: 0.0,
            length: [0; 24],
            low: [0.0; 16],
            combs: [C; 16],
            allpasses: [A; 8],
        }
    }
    pub fn init(&mut self, rate: f32) {
        const COMBS: [usize; 8] = [1617, 1557, 1491, 1422, 1356, 1277, 1188, 1116];
        const ALLPASSES: [usize; 4] = [225, 556, 441, 341];
        let scale = rate / 44100.0;
        for i in 0..24 {
            let comb = i < 16;
            let size = if comb { 8192 } else { 4096 };
            let base = if comb { COMBS[i % 8] } else { ALLPASSES[i % 4] };
            let spread = if (comb && i >= 8) || i >= 20 { 23 } else { 0 };
            self.length[i] = ((scale * base as f32).floor() as usize + spread).min(size - 2);
        }
        self.clear();
        self.set(0.75, 0.25, 0.3);
    }
    pub fn set(&mut self, room: f32, damp: f32, mix: f32) {
        let (mut wet, mut dry) = (3.0 * mix, 2.0 * (1.0 - mix));
        wet /= wet + dry;
        dry /= wet + dry;
        self.wet = wet;
        self.dry = dry;
        self.room = room * 0.28 + 0.7;
        self.damp = damp * 0.4;
    }
    pub fn clear(&mut self) {
        self.combs.iter_mut().for_each(|d| d.clear());
        self.allpasses.iter_mut().for_each(|d| d.clear());
        self.low = [0.0; 16];
        self.right = 0.0;
    }
    pub fn tick(&mut self, x: f32) -> f32 {
        let input = (x + x) * 0.015;
        let mut out = [0.0f32; 2];
        for i in 0..16 {
            let line = &mut self.combs[i];
            self.low[i] = (1.0 - self.damp) * line.tap(self.length[i] - 1) + self.damp * self.low[i];
            let fed = input + self.room * self.low[i];
            line.write(fed);
            out[i / 8] += fed;
        }
        for i in 0..8 {
            let line = &mut self.allpasses[i];
            let side = &mut out[i / 4];
            let delayed = line.tap(self.length[i + 16] - 1);
            let fed = *side + 0.5 * delayed;
            line.write(fed);
            *side = -fed + 1.5 * delayed;
        }
        self.right = out[1] * self.wet + x * self.dry;
        out[0] * self.wet + x * self.dry
    }
}

effects!(OnePole, DcBlock, Biquad, Svf, Ladder, Echo, Chorus, PitchShift, Compressor, PrcRev, JcRev, NRev, Freeverb);

const PLUCK_SIZE: usize = 8192;

/// Plucked string (Karplus-Strong, STK), down to 40 Hz.
pub struct Pluck {
    rate: f32,
    gain: f32,
    coeff: f32,
    ap_out: f32,
    zero: f32,
    lag: usize,
    noise: Noise,
    line: Delay<PLUCK_SIZE>,
}
impl Pluck {
    pub const fn new() -> Self {
        Pluck { rate: 0.0, gain: 0.0, coeff: 0.0, ap_out: 0.0, zero: 0.0, lag: 0, noise: Noise::new(), line: Delay::new() }
    }
    pub fn init(&mut self, rate: f32) {
        self.rate = rate;
        self.gain = 0.0;
        self.coeff = 0.0;
        self.lag = 1;
        self.noise.init();
        self.clear();
    }
    pub fn clear(&mut self) {
        self.line.clear();
        self.ap_out = 0.0;
        self.zero = 0.0;
    }
    // An allpass interpolated delay of lag samples plus a fraction.
    fn string(&mut self, x: f32) -> f32 {
        self.line.write(x);
        self.ap_out = self.coeff * (self.line.tap(self.lag) - self.ap_out) + self.line.tap(self.lag + 1);
        self.ap_out
    }
    pub fn note_on(&mut self, hz: f32, velocity: f32) {
        // The loop is the line, the filter (half a sample) and one sample of feedback.
        let length = (self.rate / hz - 1.5).clamp(1.5, (PLUCK_SIZE - 4) as f32);
        self.lag = (length - 0.5) as usize;
        let frac = length - self.lag as f32;
        self.coeff = (1.0 - frac) / (1.0 + frac);
        self.gain = 0.995 + hz * 0.000005;
        if self.gain >= 1.0 {
            self.gain = 0.99999;
        }
        let pole = 0.999 - velocity * 0.15;
        let mut pick = 0.0;
        let mut i = 0;
        while (i as f32) < length {
            // one period of filtered noise
            pick = (1.0 - pole) * (velocity * 0.5 * self.noise.tick()) + pole * pick;
            let back = 0.6 * self.ap_out + pick;
            self.string(back);
            i += 1;
        }
    }
    pub fn note_off(&mut self) {
        self.gain = 0.5;
    }
    pub fn tick(&mut self) -> f32 {
        let input = self.ap_out * self.gain;
        let filtered = 0.5 * input + 0.5 * self.zero;
        self.zero = input;
        3.0 * self.string(filtered)
    }
}

const CLARINET_SIZE: usize = 4096;

/// Clarinet (STK): a reed and a tube.
pub struct Clarinet {
    rate: f32,
    length: f32,
    value: f32,
    target: f32,
    speed: f32,
    out_gain: f32,
    zero: f32,
    last: f32,
    noise: Noise,
    vibrato: Osc,
    bore: Delay<CLARINET_SIZE>,
}
impl Clarinet {
    pub const fn new() -> Self {
        Clarinet {
            rate: 0.0,
            length: 0.0,
            value: 0.0,
            target: 0.0,
            speed: 0.0,
            out_gain: 0.0,
            zero: 0.0,
            last: 0.0,
            noise: Noise::new(),
            vibrato: Osc::new(),
            bore: Delay::new(),
        }
    }
    pub fn init(&mut self, rate: f32) {
        self.rate = rate;
        self.length = 100.0;
        self.speed = 0.001;
        self.out_gain = 1.0;
        self.noise.init();
        self.vibrato.init(rate);
        self.vibrato.freq(5.735);
        self.clear();
    }
    pub fn clear(&mut self) {
        self.bore.clear();
        self.vibrato.clear();
        self.value = 0.0;
        self.target = 0.0;
        self.zero = 0.0;
        self.last = 0.0;
    }
    pub fn note_on(&mut self, hz: f32, velocity: f32) {
        self.length = (self.rate / hz * 0.5 - 0.5 - 1.0).clamp(1.0, (CLARINET_SIZE - 3) as f32);
        self.target = 0.55 + velocity * 0.3;
        self.speed = velocity * 0.005;
        self.out_gain = velocity + 0.001;
    }
    pub fn note_off(&mut self) {
        self.target = 0.0;
        self.speed = 0.005;
    }
    pub fn tick(&mut self) -> f32 {
        self.value = if self.value < self.target {
            (self.value + self.speed).min(self.target)
        } else {
            (self.value - self.speed).max(self.target)
        };
        let mut breath = self.value;
        breath += breath * 0.2 * self.noise.tick();
        breath += breath * 0.1 * self.vibrato.sine();
        let back = 0.5 * self.last + 0.5 * self.zero;
        self.zero = self.last;
        let difference = -0.95 * back - breath;
        let reed = (0.7 - 0.3 * difference).clamp(-1.0, 1.0);
        self.bore.write(breath + difference * reed);
        self.last = self.bore.read(self.length);
        self.last * self.out_gain
    }
}

const FLUTE_SIZE: usize = 8192;

/// Flute (STK): a jet of air and a tube, down to 40 Hz. It plays a little sharp.
pub struct Flute {
    rate: f32,
    bore_length: f32,
    jet_length: f32,
    pole: f32,
    lowpass: f32,
    dc_in: f32,
    dc_out: f32,
    last: f32,
    value: f32,
    target: f32,
    attack: f32,
    decay: f32,
    release: f32,
    pressure: f32,
    out_gain: f32,
    stage: i32,
    noise: Noise,
    vibrato: Osc,
    bore: Delay<FLUTE_SIZE>,
    jet: Delay<FLUTE_SIZE>,
}
impl Flute {
    pub const fn new() -> Self {
        Flute {
            rate: 0.0,
            bore_length: 0.0,
            jet_length: 0.0,
            pole: 0.0,
            lowpass: 0.0,
            dc_in: 0.0,
            dc_out: 0.0,
            last: 0.0,
            value: 0.0,
            target: 0.0,
            attack: 0.0,
            decay: 0.0,
            release: 0.0,
            pressure: 0.0,
            out_gain: 0.0,
            stage: 0,
            noise: Noise::new(),
            vibrato: Osc::new(),
            bore: Delay::new(),
            jet: Delay::new(),
        }
    }
    pub fn init(&mut self, rate: f32) {
        self.rate = rate;
        self.bore_length = 100.0;
        self.jet_length = 32.0;
        self.pole = 0.7 - 0.1 * 22050.0 / rate;
        self.attack = 0.001;
        self.decay = 0.2 / (0.01 * rate);
        self.release = 0.001;
        self.pressure = 0.0;
        self.out_gain = 1.0;
        self.noise.init();
        self.vibrato.init(rate);
        self.vibrato.freq(5.925);
        self.clear();
    }
    pub fn clear(&mut self) {
        self.bore.clear();
        self.jet.clear();
        self.vibrato.clear();
        self.lowpass = 0.0;
        self.dc_in = 0.0;
        self.dc_out = 0.0;
        self.last = 0.0;
        self.value = 0.0;
        self.target = 0.0;
        self.stage = 0;
    }
    pub fn note_on(&mut self, hz: f32, velocity: f32) {
        let tube = hz * 0.66666;
        let w = TAU * tube / self.rate;
        let phase_delay = (self.pole * w.sin()).atan2(1.0 - self.pole * w.cos()) / w;
        self.bore_length = (self.rate / tube - phase_delay - 1.0).clamp(1.0, (FLUTE_SIZE - 3) as f32);
        self.jet_length = self.bore_length * 0.32;
        self.pressure = (1.1 + velocity * 0.2) / 0.8;
        self.attack = velocity * 0.02;
        self.out_gain = velocity + 0.001;
        self.target = 1.0;
        self.stage = 1;
    }
    pub fn note_off(&mut self) {
        self.release = 0.01;
        self.target = 0.0;
        self.stage = 4;
    }
    pub fn tick(&mut self) -> f32 {
        match self.stage {
            1 => {
                self.value += self.attack;
                if self.value >= self.target {
                    self.value = self.target;
                    self.target = 0.8;
                    self.stage = 2;
                }
            }
            2 => self.value = (self.value - self.decay).max(self.target),
            4 => {
                self.value -= self.release;
                if self.value <= 0.0 {
                    self.value = 0.0;
                    self.stage = 0;
                }
            }
            _ => {}
        }
        let mut breath = self.pressure * self.value;
        let noise = 0.15 * self.noise.tick();
        breath += breath * (noise + 0.05 * self.vibrato.sine());
        self.lowpass = (1.0 - self.pole) * self.last + self.pole * self.lowpass;
        let reflected = -self.lowpass;
        self.jet.write(breath - 0.5 * reflected);
        let jet = self.jet.read(self.jet_length);
        let table = (jet * (jet * jet - 1.0)).clamp(-1.0, 1.0);
        self.dc_out = table - self.dc_in + 0.99 * self.dc_out;
        self.dc_in = table;
        self.bore.write(self.dc_out + 0.5 * reflected);
        self.last = self.bore.read(self.bore_length);
        0.3 * self.last * self.out_gain
    }
}
