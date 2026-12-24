//! A sidechain compressor in Zig. The contract is in core/hafen_dsp.h, the parameters are in plugin.json.
const std = @import("std");

const max_frames = 1024;

var input: [2][2][max_frames]f32 = undefined; // input[bus][channel]
var output: [2][max_frames]f32 = undefined;
var rate: f32 = 48000;
var envelope: f32 = 0;
var threshold: f32 = -18;
var ratio: f32 = 4;
var attack_ms: f32 = 10;
var release_ms: f32 = 100;
var key: usize = 0; // the bus the level is taken from: 0 the input, 1 the sidechain

export fn hafen_prepare(sample_rate: f32) void {
    rate = sample_rate;
    envelope = 0;
}

export fn hafen_input(bus: i32, channel: i32) [*]f32 {
    return &input[@intCast(bus)][@intCast(channel)];
}

export fn hafen_output(_: i32, channel: i32) [*]f32 {
    return &output[@intCast(channel)];
}

export fn hafen_set_param(id: i32, value: f32) void {
    switch (id) {
        0 => threshold = value,
        1 => ratio = value,
        2 => attack_ms = value,
        3 => release_ms = value,
        4 => key = if (value >= 0.5) 1 else 0,
        else => {},
    }
}

export fn hafen_reset() void {
    envelope = 0;
}

fn coefficient(ms: f32) f32 {
    return @exp(-1.0 / (ms * 0.001 * rate));
}

export fn hafen_process(frames: i32) void {
    const attack = coefficient(attack_ms);
    const release = coefficient(release_ms);
    for (0..@intCast(frames)) |i| {
        const level = @max(@abs(input[key][0][i]), @abs(input[key][1][i]));
        envelope = level + (if (level > envelope) attack else release) * (envelope - level);
        const over = @max(20.0 * std.math.log10(@max(envelope, 1e-6)) - threshold, 0.0);
        const gain = std.math.pow(f32, 10, -over * (1.0 - 1.0 / ratio) / 20.0);
        output[0][i] = input[0][0][i] * gain;
        output[1][i] = input[0][1][i] * gain;
    }
}
