//! A compressor with a sidechain and optional lookahead. The contract is in core/hafen_dsp.h,
//! the buses and parameters are in plugin.json.

const MAX_FRAMES: usize = 1024;
const MAX_DELAY: usize = 2048; // 5 ms up to 384 kHz

type Stereo = [[f32; MAX_FRAMES]; 2];

struct Compressor {
    input: [Stereo; 2], // bus 0: the signal, bus 1: the sidechain
    output: Stereo,
    delayed: [[f32; MAX_DELAY]; 2],
    write: usize,
    delay: usize, // samples of lookahead, also the latency
    sample_rate: f32,
    envelope: f32,
    params: [f32; 7], // by the ids in plugin.json
}

static mut STATE: Compressor = Compressor {
    input: [[[0.0; MAX_FRAMES]; 2]; 2],
    output: [[0.0; MAX_FRAMES]; 2],
    delayed: [[0.0; MAX_DELAY]; 2],
    write: 0,
    delay: 0,
    sample_rate: 48000.0,
    envelope: 0.0,
    params: [-18.0, 4.0, 10.0, 100.0, 0.0, 0.0, 0.0],
};

// The host never calls two functions of one instance at the same time.
fn state() -> &'static mut Compressor {
    unsafe { &mut *std::ptr::addr_of_mut!(STATE) }
}

impl Compressor {
    fn reset(&mut self) {
        self.delayed = [[0.0; MAX_DELAY]; 2];
        self.envelope = 0.0;
    }

    fn process(&mut self, frames: usize) {
        let [threshold, ratio, attack_ms, release_ms, makeup, _, key] = self.params;
        let coefficient = |ms: f32| (-1.0 / (ms * 0.001 * self.sample_rate)).exp();
        let (attack, release) = (coefficient(attack_ms), coefficient(release_ms));
        let key = if key >= 0.5 { 1 } else { 0 };
        let slope = 1.0 - 1.0 / ratio;

        for i in 0..frames {
            let level = self.input[key][0][i].abs().max(self.input[key][1][i].abs());
            let smoothing = if level > self.envelope { attack } else { release };
            self.envelope = level + smoothing * (self.envelope - level);

            let over = 20.0 * self.envelope.max(1e-6).log10() - threshold;
            let gain = 10f32.powf((makeup - over.max(0.0) * slope) / 20.0);

            let read = (self.write + MAX_DELAY - self.delay) % MAX_DELAY;
            for c in 0..2 {
                self.delayed[c][self.write] = self.input[0][c][i];
                self.output[c][i] = self.delayed[c][read] * gain;
            }
            self.write = (self.write + 1) % MAX_DELAY;
        }
    }
}

#[no_mangle]
pub extern "C" fn hafen_prepare(sample_rate: f32) {
    let s = state();
    s.sample_rate = sample_rate;
    s.delay = 0; // the lookahead parameter follows
    s.reset();
}

#[no_mangle]
pub extern "C" fn hafen_input(bus: i32, channel: i32) -> *mut f32 {
    state().input[bus as usize][channel as usize].as_mut_ptr()
}

#[no_mangle]
pub extern "C" fn hafen_output(_bus: i32, channel: i32) -> *mut f32 {
    state().output[channel as usize].as_mut_ptr()
}

#[no_mangle]
pub extern "C" fn hafen_set_param(id: i32, value: f32) {
    let s = state();
    if let Some(param) = s.params.get_mut(id as usize) {
        *param = value;
    }
    if id == 5 {
        let delay = if value >= 0.5 { (0.005 * s.sample_rate).round() as usize } else { 0 };
        let delay = delay.min(MAX_DELAY - 1);
        if delay != s.delay {
            s.delay = delay;
            s.reset();
        }
    }
}

#[no_mangle]
pub extern "C" fn hafen_reset() {
    state().reset();
}

#[no_mangle]
pub extern "C" fn hafen_process(frames: i32) {
    state().process(frames as usize);
}

#[no_mangle]
pub extern "C" fn hafen_latency() -> i32 {
    state().delay as i32
}

#[no_mangle]
pub extern "C" fn hafen_tail() -> i32 {
    state().delay as i32
}
