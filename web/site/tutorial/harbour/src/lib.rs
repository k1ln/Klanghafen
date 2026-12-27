//! Harbour: a reverb. Four allpass filters smear the input, then eight delay lines feed each
//! other and are computed four at a time, so that the compiler can use SIMD (docs/simd.md).
//! The contract is in core/hafen_dsp.h, the parameters are in plugin.json.

const MAX_FRAMES: usize = 1024;
const TANK_SIZE: usize = 16384; // power of two, longer than any line
const TANK_LENGTH: [usize; 8] = [1423, 1667, 1871, 2053, 2251, 2399, 2617, 2797]; // at 48 kHz
const PRE_SIZE: usize = 65536;
const AP_SIZE: usize = 2048;
const AP_LENGTH: [usize; 2] = [142, 379]; // the diffusers, at 48 kHz

type Quad = [f32; 4]; // four delay lines in one value

#[inline(always)]
fn each(f: impl Fn(usize) -> f32) -> Quad {
    [f(0), f(1), f(2), f(3)]
}

struct Reverb {
    lines: [[f32; 8]; TANK_SIZE], // one frame of all eight lines side by side
    low: [Quad; 2],               // damping filters
    gain: [Quad; 2],              // feedback per line, from the decay time
    peak: [Quad; 2],              // how loud each line is, for the window
    length: [usize; 8],
    at: usize,
    pre: [[f32; PRE_SIZE]; 2],
    allpass: [[[f32; AP_SIZE]; 2]; 2], // [stage][channel]
    ap_length: [usize; 2],
    count: usize, // for the pre-delay and the diffusers
    pre_length: usize,
    rate: f32,
    decay: f32,
    damp: f32,
    predelay_ms: f32,
    mix: f32,
}

impl Reverb {
    /// Works out lengths and gains. Only when a setting changes, never for every sample.
    fn update(&mut self) {
        let scale = self.rate / 48000.0;
        for i in 0..8 {
            self.length[i] = ((TANK_LENGTH[i] as f32 * scale) as usize).min(TANK_SIZE - 1);
            // -60 dB after `decay` seconds.
            let g = 0.001f32.powf(self.length[i] as f32 / (self.decay * self.rate));
            self.gain[i / 4][i % 4] = g;
        }
        for i in 0..2 {
            self.ap_length[i] = ((AP_LENGTH[i] as f32 * scale) as usize).min(AP_SIZE - 1);
        }
        self.pre_length = ((self.predelay_ms * 0.001 * self.rate) as usize).min(PRE_SIZE - 1);
    }

    fn clear(&mut self) {
        self.lines.iter_mut().for_each(|frame| *frame = [0.0; 8]);
        self.low = [[0.0; 4]; 2];
        self.peak = [[0.0; 4]; 2];
        self.pre = [[0.0; PRE_SIZE]; 2];
        self.allpass = [[[0.0; AP_SIZE]; 2]; 2];
    }

    /// Pre-delay, then two allpasses that turn a click into a small cloud.
    #[inline(always)]
    fn diffuse(&mut self, channel: usize, x: f32) -> f32 {
        self.pre[channel][self.count & (PRE_SIZE - 1)] = x;
        let mut y = self.pre[channel][self.count.wrapping_sub(self.pre_length) & (PRE_SIZE - 1)];
        for stage in 0..2 {
            let line = &mut self.allpass[stage][channel];
            let late = line[self.count.wrapping_sub(self.ap_length[stage]) & (AP_SIZE - 1)];
            let v = y - 0.6 * late;
            line[self.count & (AP_SIZE - 1)] = v;
            y = late + 0.6 * v;
        }
        y
    }

    /// Four lines, each at its own delay.
    #[inline(always)]
    fn read(&self, first: usize) -> Quad {
        each(|i| self.lines[(self.at + TANK_SIZE - self.length[first + i]) & (TANK_SIZE - 1)][first + i])
    }

    /// One sample through the tank.
    #[inline(always)]
    fn tank(&mut self, in_l: f32, in_r: f32) -> (f32, f32) {
        let (a, b) = (self.read(0), self.read(4));
        let (low, damp) = (self.low, self.damp);
        self.low[0] = each(|i| a[i] + (low[0][i] - a[i]) * damp);
        self.low[1] = each(|i| b[i] + (low[1][i] - b[i]) * damp);
        let a = each(|i| self.low[0][i] * self.gain[0][i]);
        let b = each(|i| self.low[1][i] * self.gain[1][i]);
        let s = each(|i| a[i] + b[i]);
        let share = 0.25 * (s[0] + s[1] + s[2] + s[3]); // every line feeds every line, lossless
        let write_a = each(|i| a[i] + (in_l - share));
        let write_b = each(|i| b[i] + (in_r - share));
        let frame = &mut self.lines[self.at];
        frame[..4].copy_from_slice(&write_a);
        frame[4..].copy_from_slice(&write_b);
        self.at = (self.at + 1) & (TANK_SIZE - 1);
        let peak = self.peak;
        self.peak[0] = each(|i| peak[0][i].max(a[i].abs()));
        self.peak[1] = each(|i| peak[1][i].max(b[i].abs()));
        (a[0] - a[1] + a[2] - a[3], b[0] - b[1] + b[2] - b[3])
    }
}

static mut REVERB: Reverb = Reverb {
    lines: [[0.0; 8]; TANK_SIZE],
    low: [[0.0; 4]; 2],
    gain: [[0.0; 4]; 2],
    peak: [[0.0; 4]; 2],
    length: [1; 8],
    at: 0,
    pre: [[0.0; PRE_SIZE]; 2],
    allpass: [[[0.0; AP_SIZE]; 2]; 2],
    ap_length: [1; 2],
    count: 0,
    pre_length: 0,
    rate: 48000.0,
    decay: 2.8,
    damp: 0.3,
    predelay_ms: 20.0,
    mix: 0.35,
};
static mut INPUT: [[f32; MAX_FRAMES]; 2] = [[0.0; MAX_FRAMES]; 2];
static mut OUTPUT: [[f32; MAX_FRAMES]; 2] = [[0.0; MAX_FRAMES]; 2];
static mut DISPLAY: [f32; 16] = [0.0; 16];

// The host never calls two functions of one instance at the same time.
fn reverb() -> &'static mut Reverb {
    unsafe { &mut *core::ptr::addr_of_mut!(REVERB) }
}

#[no_mangle]
pub extern "C" fn hafen_prepare(sample_rate: f32) {
    let r = reverb();
    r.rate = sample_rate;
    r.clear();
    r.update();
}

#[no_mangle]
pub extern "C" fn hafen_reset() {
    reverb().clear();
}

#[no_mangle]
pub extern "C" fn hafen_input(_bus: i32, channel: i32) -> *mut f32 {
    unsafe { core::ptr::addr_of_mut!(INPUT[channel as usize]) as *mut f32 }
}

#[no_mangle]
pub extern "C" fn hafen_output(_bus: i32, channel: i32) -> *mut f32 {
    unsafe { core::ptr::addr_of_mut!(OUTPUT[channel as usize]) as *mut f32 }
}

#[no_mangle]
pub extern "C" fn hafen_display() -> *mut f32 {
    unsafe { core::ptr::addr_of_mut!(DISPLAY) as *mut f32 }
}

#[no_mangle]
pub extern "C" fn hafen_set_param(id: i32, value: f32) {
    let r = reverb();
    match id {
        0 => r.decay = value,
        1 => r.damp = value * 0.009,
        2 => r.predelay_ms = value,
        3 => r.mix = value / 100.0,
        _ => {}
    }
    r.update();
}

#[no_mangle]
pub extern "C" fn hafen_tail() -> i32 {
    let r = reverb();
    ((r.decay + r.predelay_ms * 0.001) * r.rate) as i32
}

#[no_mangle]
pub extern "C" fn hafen_process(frames: i32) {
    let r = reverb();
    r.peak = [[0.0; 4]; 2];
    for f in 0..frames as usize {
        let (dry_l, dry_r) = unsafe { (INPUT[0][f], INPUT[1][f]) };
        let (l, right) = (r.diffuse(0, dry_l), r.diffuse(1, dry_r));
        r.count = r.count.wrapping_add(1);
        let (wet_l, wet_r) = r.tank(l, right);
        unsafe {
            OUTPUT[0][f] = dry_l + (0.5 * wet_l - dry_l) * r.mix;
            OUTPUT[1][f] = dry_r + (0.5 * wet_r - dry_r) * r.mix;
        }
    }
    // The eight lines, for the lights in the window.
    for i in 0..8 {
        unsafe { DISPLAY[i] = r.peak[i / 4][i % 4] };
    }
}
