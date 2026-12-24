//! Plucked strings in a reverb, built from the library in lib/rust. The contract is in
//! core/hafen_dsp.h, the parameters are in plugin.json, the blocks in docs/library.md.

use hafen_dsp::*;

const MAX_FRAMES: usize = 1024;
const STRINGS: usize = 6;

struct Synth {
    strings: [Pluck; STRINGS],
    ids: [(i32, i32, i32); STRINGS], // note id, channel, key; key -1: let go
    next: usize,
    centre: DcBlock, // takes out the constant offset a pluck leaves
    reverb: Freeverb,
    output: [[f32; MAX_FRAMES]; 2],
    amount: f32,
    room: f32,
    level: f32,
}

static mut STATE: Synth = Synth {
    strings: [const { Pluck::new() }; STRINGS],
    ids: [(0, 0, -1); STRINGS],
    next: 0,
    centre: DcBlock::new(),
    reverb: Freeverb::new(),
    output: [[0.0; MAX_FRAMES]; 2],
    amount: 0.3,
    room: 0.7,
    level: 0.5,
};

// The host never calls two functions of one instance at the same time.
fn state() -> &'static mut Synth {
    unsafe { &mut *std::ptr::addr_of_mut!(STATE) }
}

#[no_mangle]
pub extern "C" fn hafen_reset() {
    let s = state();
    s.strings.iter_mut().for_each(Pluck::clear);
    s.ids = [(0, 0, -1); STRINGS];
    s.centre.clear();
    s.reverb.clear();
}

#[no_mangle]
pub extern "C" fn hafen_prepare(sample_rate: f32) {
    let s = state();
    s.strings.iter_mut().for_each(|string| string.init(sample_rate));
    s.centre.init();
    s.reverb.init(sample_rate);
    hafen_reset();
}

#[no_mangle]
pub extern "C" fn hafen_output(_bus: i32, channel: i32) -> *mut f32 {
    state().output[channel as usize].as_mut_ptr()
}

#[no_mangle]
pub extern "C" fn hafen_set_param(id: i32, value: f32) {
    let s = state();
    match id {
        0 => s.amount = value / 100.0,
        1 => s.room = value / 100.0,
        2 => s.level = db(value),
        _ => {}
    }
    s.reverb.set(s.room, 0.25, s.amount);
}

#[no_mangle]
pub extern "C" fn hafen_note_on(note_id: i32, channel: i32, key: i32, velocity: f32) {
    let s = state();
    let i = s.next; // the strings take turns
    s.next = (s.next + 1) % STRINGS;
    s.ids[i] = (note_id, channel, key);
    s.strings[i].note_on(note_hz(key as f32), velocity);
}

#[no_mangle]
pub extern "C" fn hafen_note_off(note_id: i32, channel: i32, key: i32, _velocity: f32) {
    let s = state();
    // -1 in a note off means "any".
    let matches = |wanted: i32, actual: i32| wanted == -1 || wanted == actual;
    for (string, id) in s.strings.iter_mut().zip(s.ids.iter_mut()) {
        if id.2 >= 0 && matches(note_id, id.0) && matches(channel, id.1) && matches(key, id.2) {
            string.note_off();
            id.2 = -1;
        }
    }
}

#[no_mangle]
pub extern "C" fn hafen_tail() -> i32 {
    6 * 48000
}

#[no_mangle]
pub extern "C" fn hafen_process(frames: i32) {
    let s = state();
    for i in 0..frames as usize {
        let x: f32 = s.strings.iter_mut().map(Pluck::tick).sum();
        s.output[0][i] = s.level * s.reverb.tick(s.centre.tick(x));
        s.output[1][i] = s.level * s.reverb.right;
    }
}
