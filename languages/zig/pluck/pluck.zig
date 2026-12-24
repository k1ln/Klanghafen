//! Plucked strings in a reverb, built from the library in lib/zig. The contract is in
//! core/hafen_dsp.h, the parameters are in plugin.json, the blocks in docs/library.md.
const hf = @import("hafen");

const max_frames = 1024;

const String = struct {
    pluck: hf.Pluck = .{},
    note_id: i32 = 0,
    channel: i32 = 0,
    key: i32 = -1, // -1: let go
};

var strings: [6]String = @splat(.{});
var next: usize = 0;
var centre: hf.DcBlock = .{}; // takes out the constant offset a pluck leaves
var reverb: hf.Freeverb = .{};
var output: [2][max_frames]f32 = undefined;
var amount: f32 = 0.3;
var room: f32 = 0.7;
var level: f32 = 0.5;

// -1 in a note off means "any".
fn matches(wanted: i32, actual: i32) bool {
    return wanted == -1 or wanted == actual;
}

export fn hafen_reset() void {
    for (&strings) |*s| {
        s.pluck.clear();
        s.key = -1;
    }
    centre.clear();
    reverb.clear();
}

export fn hafen_prepare(sample_rate: f32) void {
    for (&strings) |*s| s.pluck.init(sample_rate);
    centre.init();
    reverb.init(sample_rate);
    hafen_reset();
}

export fn hafen_output(_: i32, channel: i32) [*]f32 {
    return &output[@intCast(channel)];
}

export fn hafen_set_param(id: i32, value: f32) void {
    switch (id) {
        0 => amount = value / 100.0,
        1 => room = value / 100.0,
        2 => level = hf.db(value),
        else => {},
    }
    reverb.set(room, 0.25, amount);
}

export fn hafen_note_on(note_id: i32, channel: i32, key: i32, velocity: f32) void {
    const s = &strings[next]; // the strings take turns
    next = (next + 1) % strings.len;
    s.note_id = note_id;
    s.channel = channel;
    s.key = key;
    s.pluck.noteOn(hf.noteHz(@floatFromInt(key)), velocity);
}

export fn hafen_note_off(note_id: i32, channel: i32, key: i32, _: f32) void {
    for (&strings) |*s| {
        if (s.key >= 0 and matches(note_id, s.note_id) and matches(channel, s.channel) and matches(key, s.key)) {
            s.pluck.noteOff();
            s.key = -1;
        }
    }
}

export fn hafen_tail() i32 {
    return 6 * 48000;
}

export fn hafen_process(frames: i32) void {
    for (0..@intCast(frames)) |i| {
        var x: f32 = 0;
        for (&strings) |*s| x += s.pluck.tick();
        output[0][i] = level * reverb.tick(centre.tick(x));
        output[1][i] = level * reverb.right;
    }
}
