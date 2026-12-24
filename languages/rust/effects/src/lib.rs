//! Drive, filter, echo and reverb in a row, built from the library in lib/rust. The contract is in
//! core/hafen_dsp.h, the parameters are in plugin.json, the blocks in docs/library.md.

use hafen_dsp::*;

const MAX_FRAMES: usize = 1024;

// One per channel.
struct Channel {
    drive: Drive,
    filter: Svf,
    echo: Echo,
    reverb: Freeverb,
    input: [f32; MAX_FRAMES],
    output: [f32; MAX_FRAMES],
}

const CHANNEL: Channel = Channel {
    drive: Drive(0.2),
    filter: Svf::new(),
    echo: Echo::new(),
    reverb: Freeverb::new(),
    input: [0.0; MAX_FRAMES],
    output: [0.0; MAX_FRAMES],
};

static mut STATE: [Channel; 2] = [CHANNEL; 2];

// The host never calls two functions of one instance at the same time.
fn state() -> &'static mut [Channel; 2] {
    unsafe { &mut *std::ptr::addr_of_mut!(STATE) }
}

#[no_mangle]
pub extern "C" fn hafen_reset() {
    for c in state() {
        c.filter.clear();
        c.echo.clear();
        c.reverb.clear();
    }
}

#[no_mangle]
pub extern "C" fn hafen_prepare(sample_rate: f32) {
    for c in state() {
        c.filter.init(sample_rate);
        c.echo.init(sample_rate);
        c.reverb.init(sample_rate);
    }
}

#[no_mangle]
pub extern "C" fn hafen_input(_bus: i32, channel: i32) -> *mut f32 {
    state()[channel as usize].input.as_mut_ptr()
}

#[no_mangle]
pub extern "C" fn hafen_output(_bus: i32, channel: i32) -> *mut f32 {
    state()[channel as usize].output.as_mut_ptr()
}

#[no_mangle]
pub extern "C" fn hafen_set_param(id: i32, value: f32) {
    for (i, c) in state().iter_mut().enumerate() {
        match id {
            0 => c.drive.0 = value / 100.0,
            1 => c.filter.set(value, 0.707),
            2 => c.echo.set(if i == 0 { 0.25 } else { 0.375 }, 0.35, value / 100.0), // seconds
            3 => c.reverb.set(0.7, 0.25, value / 100.0),
            _ => {}
        }
    }
}

#[no_mangle]
pub extern "C" fn hafen_tail() -> i32 {
    6 * 48000
}

#[no_mangle]
pub extern "C" fn hafen_process(frames: i32) {
    for (side, c) in state().iter_mut().enumerate() {
        for i in 0..frames as usize {
            let x = c.input[i].pipe(&mut c.drive).pipe(&mut c.filter).pipe(&mut c.echo).pipe(&mut c.reverb);
            // The right side of the second reverb: wider.
            c.output[i] = if side == 0 { x } else { c.reverb.right };
        }
    }
}
