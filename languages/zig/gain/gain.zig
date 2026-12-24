//! Gain in Zig. The contract is in core/hafen_dsp.h, the parameters are in plugin.json.
const std = @import("std");

const max_frames = 1024;

var input: [2][max_frames]f32 = undefined;
var output: [2][max_frames]f32 = undefined;
var db: f32 = 0; // parameter 0
var current: f32 = 1;
var snap = true;

export fn hafen_prepare(_: f32) void {
    snap = true;
}

export fn hafen_input(_: i32, channel: i32) [*]f32 {
    return &input[@intCast(channel)];
}

export fn hafen_output(_: i32, channel: i32) [*]f32 {
    return &output[@intCast(channel)];
}

export fn hafen_set_param(id: i32, value: f32) void {
    if (id == 0) db = value;
}

export fn hafen_process(frames: i32) void {
    const n: usize = @intCast(frames);
    const end = std.math.pow(f32, 10, db / 20);
    if (snap) {
        current = end;
        snap = false;
    }
    const step = (end - current) / @as(f32, @floatFromInt(frames));
    for (&input, &output) |*in, *out| {
        for (in[0..n], out[0..n], 1..) |x, *y, i| {
            y.* = x * (current + step * @as(f32, @floatFromInt(i)));
        }
    }
    current = end;
}
