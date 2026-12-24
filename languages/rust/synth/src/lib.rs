//! A synth in Rust: 8 sine voices, per-note tuning and pitch bend. The contract is in
//! core/hafen_dsp.h, the parameters are in plugin.json.

const MAX_FRAMES: usize = 1024;
const TUNING: i32 = 2; // HAFEN_EXPRESSION_TUNING

#[derive(Clone, Copy)]
struct Voice {
    active: bool,
    released: bool,
    note_id: i32,
    channel: i32,
    key: i32,
    velocity: f32,
    tuning: f32,
    phase: f32,
    envelope: f32,
    fall: f32,
    age: u32,
}

const SILENT: Voice = Voice {
    active: false,
    released: false,
    note_id: -1,
    channel: 0,
    key: 0,
    velocity: 0.0,
    tuning: 0.0,
    phase: 0.0,
    envelope: 0.0,
    fall: 0.0,
    age: 0,
};

impl Voice {
    // -1 in a note off or an expression means "any".
    fn is(&self, note_id: i32, channel: i32, key: i32) -> bool {
        let matches = |wanted: i32, actual: i32| wanted == -1 || wanted == actual;
        self.active && matches(note_id, self.note_id) && matches(channel, self.channel) && matches(key, self.key)
    }
}

struct Synth {
    voices: [Voice; 8],
    output: [[f32; MAX_FRAMES]; 2],
    bend: [f32; 16], // semitones, per MIDI channel
    rate: f32,
    attack_ms: f32,
    release_ms: f32,
    level: f32,
    notes: u32,
}

static mut STATE: Synth = Synth {
    voices: [SILENT; 8],
    output: [[0.0; MAX_FRAMES]; 2],
    bend: [0.0; 16],
    rate: 48000.0,
    attack_ms: 5.0,
    release_ms: 100.0,
    level: 0.25,
    notes: 0,
};

// The host never calls two functions of one instance at the same time.
fn state() -> &'static mut Synth {
    unsafe { &mut *std::ptr::addr_of_mut!(STATE) }
}

impl Synth {
    fn process(&mut self, frames: usize) {
        let rise = 1.0 / (self.attack_ms * 0.001 * self.rate);
        let [left, right] = &mut self.output;
        left[..frames].fill(0.0);
        for v in self.voices.iter_mut().filter(|v| v.active) {
            let semitones = (v.key - 69) as f32 + v.tuning + self.bend[(v.channel & 0x0f) as usize];
            let step = 440.0 * (semitones / 12.0).exp2() / self.rate;
            for out in left[..frames].iter_mut() {
                if v.released {
                    v.envelope -= v.fall;
                    if v.envelope <= 0.0 {
                        v.active = false;
                        break;
                    }
                } else {
                    v.envelope = (v.envelope + rise).min(1.0);
                }
                *out += (std::f32::consts::TAU * v.phase).sin() * v.envelope * v.velocity * self.level;
                v.phase = (v.phase + step).fract();
            }
        }
        right[..frames].copy_from_slice(&left[..frames]);
    }
}

#[no_mangle]
pub extern "C" fn hafen_reset() {
    state().voices = [SILENT; 8];
    state().bend = [0.0; 16];
}

#[no_mangle]
pub extern "C" fn hafen_prepare(sample_rate: f32) {
    state().rate = sample_rate;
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
        0 => s.attack_ms = value,
        1 => s.release_ms = value,
        2 => s.level = 10f32.powf(value / 20.0),
        _ => {}
    }
}

#[no_mangle]
pub extern "C" fn hafen_note_on(note_id: i32, channel: i32, key: i32, velocity: f32) {
    let s = state();
    s.notes += 1;
    let age = s.notes;
    // A free voice, or else the oldest.
    let voice = s.voices.iter_mut().min_by_key(|v| (v.active, v.age)).unwrap();
    *voice = Voice { active: true, note_id, channel, key, velocity, age, ..SILENT };
}

#[no_mangle]
pub extern "C" fn hafen_note_off(note_id: i32, channel: i32, key: i32, _velocity: f32) {
    let s = state();
    let release = s.release_ms * 0.001 * s.rate;
    for v in s.voices.iter_mut().filter(|v| v.is(note_id, channel, key) && !v.released) {
        v.released = true;
        v.fall = v.envelope / release;
    }
}

#[no_mangle]
pub extern "C" fn hafen_note_expression(note_id: i32, channel: i32, key: i32, expression: i32, value: f32) {
    if expression == TUNING {
        for v in state().voices.iter_mut().filter(|v| v.is(note_id, channel, key)) {
            v.tuning = value;
        }
    }
}

#[no_mangle]
pub extern "C" fn hafen_midi(status: i32, data1: i32, data2: i32) {
    if status & 0xf0 == 0xe0 {
        // pitch bend, by 2 semitones
        state().bend[(status & 0x0f) as usize] = 2.0 * ((data2 << 7 | data1) - 8192) as f32 / 8192.0;
    }
}

#[no_mangle]
pub extern "C" fn hafen_tail() -> i32 {
    (state().release_ms * 0.001 * state().rate) as i32 + 1
}

#[no_mangle]
pub extern "C" fn hafen_process(frames: i32) {
    state().process(frames as usize);
}
