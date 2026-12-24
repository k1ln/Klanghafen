//! Gain in Rust. The contract is in core/hafen_dsp.h.

const MAX_FRAMES: usize = 1024;

struct Gain {
    buffers: [[f32; MAX_FRAMES]; 2],
    db: f32, // parameter 0
    current: f32,
    snap: bool,
}

static mut GAIN: Gain = Gain { buffers: [[0.0; MAX_FRAMES]; 2], db: 0.0, current: 1.0, snap: true };

// The host never calls two functions of one instance at the same time.
fn gain() -> &'static mut Gain {
    unsafe { &mut *std::ptr::addr_of_mut!(GAIN) }
}

#[no_mangle]
pub extern "C" fn hafen_prepare(_sample_rate: f32) {
    gain().snap = true;
}

#[no_mangle]
pub extern "C" fn hafen_buffer(channel: i32) -> *mut f32 {
    gain().buffers[channel as usize].as_mut_ptr()
}

#[no_mangle]
pub extern "C" fn hafen_set_param(index: i32, value: f32) {
    if index == 0 {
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
    for channel in g.buffers.iter_mut() {
        for (i, sample) in channel.iter_mut().take(frames as usize).enumerate() {
            *sample *= g.current + step * (i + 1) as f32;
        }
    }
    g.current = end;
}
