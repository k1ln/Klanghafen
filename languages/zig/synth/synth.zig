//! A synth in Zig: 8 sine voices, per-note tuning and pitch bend. The contract is in
//! core/hafen_dsp.h, the parameters are in plugin.json.
const std = @import("std");

const max_frames = 1024;
const tuning_expression = 2; // HAFEN_EXPRESSION_TUNING

const Voice = struct {
    active: bool = false,
    released: bool = false,
    note_id: i32 = -1,
    channel: i32 = 0,
    key: i32 = 0,
    velocity: f32 = 0,
    tuning: f32 = 0,
    phase: f32 = 0,
    envelope: f32 = 0,
    fall: f32 = 0,
    age: u32 = 0,

    // -1 in a note off or an expression means "any".
    fn is(v: Voice, note_id: i32, channel: i32, key: i32) bool {
        return v.active and matches(note_id, v.note_id) and matches(channel, v.channel) and matches(key, v.key);
    }
};

fn matches(wanted: i32, actual: i32) bool {
    return wanted == -1 or wanted == actual;
}

var voices: [8]Voice = @splat(.{});
var output: [2][max_frames]f32 = undefined;
var bend: [16]f32 = @splat(0); // semitones, per MIDI channel
var rate: f32 = 48000;
var attack_ms: f32 = 5;
var release_ms: f32 = 100;
var level: f32 = 0.25;
var notes: u32 = 0;

export fn hafen_reset() void {
    voices = @splat(.{});
    bend = @splat(0);
}

export fn hafen_prepare(sample_rate: f32) void {
    rate = sample_rate;
    hafen_reset();
}

export fn hafen_output(_: i32, channel: i32) [*]f32 {
    return &output[@intCast(channel)];
}

export fn hafen_set_param(id: i32, value: f32) void {
    switch (id) {
        0 => attack_ms = value,
        1 => release_ms = value,
        2 => level = std.math.pow(f32, 10, value / 20.0),
        else => {},
    }
}

export fn hafen_note_on(note_id: i32, channel: i32, key: i32, velocity: f32) void {
    var voice = &voices[0];
    for (&voices) |*v| { // a free voice, or else the oldest
        if (!v.active) {
            voice = v;
            break;
        }
        if (v.age < voice.age) voice = v;
    }
    notes += 1;
    voice.* = .{ .active = true, .note_id = note_id, .channel = channel, .key = key, .velocity = velocity, .age = notes };
}

export fn hafen_note_off(note_id: i32, channel: i32, key: i32, _: f32) void {
    for (&voices) |*v| {
        if (v.is(note_id, channel, key) and !v.released) {
            v.released = true;
            v.fall = v.envelope / (release_ms * 0.001 * rate);
        }
    }
}

export fn hafen_note_expression(note_id: i32, channel: i32, key: i32, expression: i32, value: f32) void {
    if (expression != tuning_expression) return;
    for (&voices) |*v| {
        if (v.is(note_id, channel, key)) v.tuning = value;
    }
}

export fn hafen_midi(status: i32, data1: i32, data2: i32) void {
    if (status & 0xf0 != 0xe0) return; // pitch bend, by 2 semitones
    bend[@intCast(status & 0x0f)] = 2.0 * @as(f32, @floatFromInt(((data2 << 7) | data1) - 8192)) / 8192.0;
}

export fn hafen_tail() i32 {
    return @as(i32, @intFromFloat(release_ms * 0.001 * rate)) + 1;
}

export fn hafen_process(frames: i32) void {
    const n: usize = @intCast(frames);
    const rise = 1.0 / (attack_ms * 0.001 * rate);
    @memset(output[0][0..n], 0);
    for (&voices) |*v| {
        if (!v.active) continue;
        const semitones = @as(f32, @floatFromInt(v.key - 69)) + v.tuning + bend[@intCast(v.channel & 0x0f)];
        const step = 440.0 * std.math.pow(f32, 2, semitones / 12.0) / rate;
        for (output[0][0..n]) |*out| {
            if (v.released) {
                v.envelope -= v.fall;
                if (v.envelope <= 0) {
                    v.active = false;
                    break;
                }
            } else {
                v.envelope = @min(v.envelope + rise, 1.0);
            }
            out.* += @sin(std.math.tau * v.phase) * v.envelope * v.velocity * level;
            v.phase += step;
            v.phase -= @floor(v.phase);
        }
    }
    @memcpy(output[1][0..n], output[0][0..n]);
}
