//! Gain in Zig. The contract is in core/hafen_dsp.h.
const std = @import("std");

const max_frames = 1024;

var buffers: [2][max_frames]f32 = undefined;
var db: f32 = 0; // parameter 0
var current: f32 = 1;
var snap = true;

export fn hafen_prepare(_: f32) void {
    snap = true;
}

export fn hafen_buffer(channel: i32) [*]f32 {
    return &buffers[@intCast(channel)];
}

export fn hafen_set_param(index: i32, value: f32) void {
    if (index == 0) db = value;
}

export fn hafen_process(frames: i32) void {
    const n: usize = @intCast(frames);
    const end = std.math.pow(f32, 10, db / 20);
    if (snap) {
        current = end;
        snap = false;
    }
    const step = (end - current) / @as(f32, @floatFromInt(frames));
    for (&buffers) |*channel| {
        for (channel[0..n], 1..) |*sample, i| {
            sample.* *= current + step * @as(f32, @floatFromInt(i));
        }
    }
    current = end;
}
