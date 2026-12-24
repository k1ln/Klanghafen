//! Drive, filter, echo and reverb in a row, built from the library in lib/zig. The contract is in
//! core/hafen_dsp.h, the parameters are in plugin.json, the blocks in docs/library.md.
const hf = @import("hafen");

const max_frames = 1024;

// One per channel.
const Channel = struct {
    drive: hf.Drive = .{ .amount = 0.2 },
    filter: hf.Svf = .{},
    echo: hf.Echo = .{},
    reverb: hf.Freeverb = .{},
};

var channels: [2]Channel = @splat(.{});
var input: [2][max_frames]f32 = undefined;
var output: [2][max_frames]f32 = undefined;

export fn hafen_reset() void {
    for (&channels) |*c| {
        c.filter.clear();
        c.echo.clear();
        c.reverb.clear();
    }
}

export fn hafen_prepare(sample_rate: f32) void {
    for (&channels) |*c| {
        c.filter.init(sample_rate);
        c.echo.init(sample_rate);
        c.reverb.init(sample_rate);
    }
}

export fn hafen_input(_: i32, channel: i32) [*]f32 {
    return &input[@intCast(channel)];
}

export fn hafen_output(_: i32, channel: i32) [*]f32 {
    return &output[@intCast(channel)];
}

export fn hafen_set_param(id: i32, value: f32) void {
    for (&channels, 0..) |*c, i| {
        switch (id) {
            0 => c.drive.amount = value / 100.0,
            1 => c.filter.set(value, 0.707),
            2 => c.echo.set(if (i == 0) 0.25 else 0.375, 0.35, value / 100.0), // seconds
            3 => c.reverb.set(0.7, 0.25, value / 100.0),
            else => {},
        }
    }
}

export fn hafen_tail() i32 {
    return 6 * 48000;
}

export fn hafen_process(frames: i32) void {
    for (&channels, 0..) |*c, side| {
        for (0..@intCast(frames)) |i| {
            const x = hf.pipe(input[side][i], .{ &c.drive, &c.filter, &c.echo, &c.reverb });
            // The right side of the second reverb: wider.
            output[side][i] = if (side == 0) x else c.reverb.right;
        }
    }
}
