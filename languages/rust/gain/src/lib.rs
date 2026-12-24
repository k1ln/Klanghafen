//! Gain in Rust. The contract is in core/hafen_dsp.h, the parameters are in plugin.json.

const MAX_FRAMES: usize = 1024;

struct Gain {
    input: [[f32; MAX_FRAMES]; 2],
    output: [[f32; MAX_FRAMES]; 2],
    db: f32, // parameter 0
    current: f32,
    snap: bool,
}

static mut GAIN: Gain = Gain {
    input: [[0.0; MAX_FRAMES]; 2],
    output: [[0.0; MAX_FRAMES]; 2],
    db: 0.0,
    current: 1.0,
    snap: true,
};

// The host never calls two functions of one instance at the same time.
fn gain() -> &'static mut Gain {
    unsafe { &mut *std::ptr::addr_of_mut!(GAIN) }
}

#[no_mangle]
pub extern "C" fn hafen_prepare(_sample_rate: f32) {
    gain().snap = true;
}

#[no_mangle]
pub extern "C" fn hafen_input(_bus: i32, channel: i32) -> *mut f32 {
    gain().input[channel as usize].as_mut_ptr()
}

#[no_mangle]
pub extern "C" fn hafen_output(_bus: i32, channel: i32) -> *mut f32 {
    gain().output[channel as usize].as_mut_ptr()
}

#[no_mangle]
pub extern "C" fn hafen_set_param(id: i32, value: f32) {
    if id == 0 {
        gain().db = value;
    }
}

#[no_mangle]
pub extern "C" fn hafen_process(frames: i32) {
    let g = gain();
    let end = 10f32.powf(g.db / 20.0);
    if g.snap {
        g.current = end;
        g.snap = false;
    }
    let step = (end - g.current) / frames as f32;
    for (input, output) in g.input.iter().zip(g.output.iter_mut()) {
        for i in 0..frames as usize {
            output[i] = input[i] * (g.current + step * (i + 1) as f32);
        }
    }
    g.current = end;
}
