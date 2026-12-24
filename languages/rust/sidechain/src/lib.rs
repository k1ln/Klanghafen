//! A sidechain compressor in Rust. The contract is in core/hafen_dsp.h, the parameters are in
//! plugin.json. examples/compressor adds lookahead.

const MAX_FRAMES: usize = 1024;

struct Compressor {
    input: [[[f32; MAX_FRAMES]; 2]; 2], // input[bus][channel]
    output: [[f32; MAX_FRAMES]; 2],
    rate: f32,
    envelope: f32,
    params: [f32; 5], // by the ids in plugin.json
}

static mut STATE: Compressor = Compressor {
    input: [[[0.0; MAX_FRAMES]; 2]; 2],
    output: [[0.0; MAX_FRAMES]; 2],
    rate: 48000.0,
    envelope: 0.0,
    params: [-18.0, 4.0, 10.0, 100.0, 0.0],
};

// The host never calls two functions of one instance at the same time.
fn state() -> &'static mut Compressor {
    unsafe { &mut *std::ptr::addr_of_mut!(STATE) }
}

#[no_mangle]
pub extern "C" fn hafen_prepare(sample_rate: f32) {
    state().rate = sample_rate;
    state().envelope = 0.0;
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
    if let Some(param) = state().params.get_mut(id as usize) {
        *param = value;
    }
}

#[no_mangle]
pub extern "C" fn hafen_reset() {
    state().envelope = 0.0;
}

#[no_mangle]
pub extern "C" fn hafen_process(frames: i32) {
    let s = state();
    let [threshold, ratio, attack_ms, release_ms, key] = s.params;
    let coefficient = |ms: f32| (-1.0 / (ms * 0.001 * s.rate)).exp();
    let (attack, release) = (coefficient(attack_ms), coefficient(release_ms));
    let key = (key >= 0.5) as usize; // the bus the level is taken from

    for i in 0..frames as usize {
        let level = s.input[key][0][i].abs().max(s.input[key][1][i].abs());
        let smoothing = if level > s.envelope { attack } else { release };
        s.envelope = level + smoothing * (s.envelope - level);
        let over = (20.0 * s.envelope.max(1e-6).log10() - threshold).max(0.0);
        let gain = 10f32.powf(-over * (1.0 - 1.0 / ratio) / 20.0);
        for c in 0..2 {
            s.output[c][i] = s.input[0][c][i] * gain;
        }
    }
}
