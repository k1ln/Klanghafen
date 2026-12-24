//! See core/test/library/c/kit.c: the same blocks, the same way.
const hf = @import("hafen");

var output: [2][1024]f32 = undefined;
var rate: f32 = 0;
var block: i32 = 0;
var t: i32 = 0;

var noise: hf.Noise = .{};
var source: hf.Osc = .{};
var osc: hf.Osc = .{};
var adsr: hf.Adsr = .{};
var onepole: hf.OnePole = .{};
var dcblock: hf.DcBlock = .{};
var biquad: hf.Biquad = .{};
var svf: hf.Svf = .{};
var delay: hf.Delay(4096) = .{};
var echo: hf.Echo = .{};
var chorus: hf.Chorus = .{};
var pitch: hf.PitchShift = .{};
var drive: hf.Drive = .{ .amount = 0.6 };
var compressor: hf.Compressor = .{};
var prcrev: hf.PrcRev = .{};
var jcrev: hf.JcRev = .{};
var nrev: hf.NRev = .{};
var freeverb: hf.Freeverb = .{};
var pluck: hf.Pluck = .{};
var clarinet: hf.Clarinet = .{};
var flute: hf.Flute = .{};
var ladder: hf.Ladder = .{};

fn start() void {
    t = 0;
    noise.init();
    source.init(rate);
    source.freq(110);
    osc.init(rate);
    osc.freq(1234);
    switch (block) {
        4 => {
            adsr.init(rate);
            adsr.set(0.01, 0.05, 0.5, 0.1);
            adsr.on();
        },
        5 => {
            onepole.init(rate);
            onepole.set(800);
        },
        6 => dcblock.init(),
        7...13 => {
            biquad.init(rate);
            biquad.set(@enumFromInt(block - 7), 900, 2, 6);
        },
        14...16 => {
            svf.init(rate);
            svf.set(700, 4);
        },
        17 => delay.init(),
        18 => {
            echo.init(rate);
            echo.set(0.11, 0.5, 0.5);
        },
        19 => {
            chorus.init(rate);
            chorus.set(15, 1.5, 0.3, 0.5);
        },
        20 => {
            pitch.init(rate);
            pitch.set(1.5, 0.8);
        },
        22 => compressor.init(rate),
        23 => {
            prcrev.init(rate);
            prcrev.set(1.5, 0.4);
        },
        24 => {
            jcrev.init(rate);
            jcrev.set(1.5, 0.4);
        },
        25 => {
            nrev.init(rate);
            nrev.set(1.5, 0.4);
        },
        26 => {
            freeverb.init(rate);
            freeverb.set(0.6, 0.4, 0.5);
        },
        27 => {
            pluck.init(rate);
            pluck.noteOn(220, 0.8);
        },
        28 => {
            clarinet.init(rate);
            clarinet.noteOn(220, 0.8);
        },
        29 => {
            flute.init(rate);
            flute.noteOn(440, 0.8);
        },
        30 => {
            ladder.init(rate);
            ladder.set(700, 0.8, 2);
        },
        else => {},
    }
}

export fn hafen_prepare(sample_rate: f32) void {
    rate = sample_rate;
    block = 0;
    start();
}
export fn hafen_output(_: i32, channel: i32) [*]f32 {
    return &output[@intCast(channel)];
}
export fn hafen_set_param(_: i32, value: f32) void {
    block = @intFromFloat(value);
    start();
}

export fn hafen_process(frames: i32) void {
    for (0..@intCast(frames)) |i| {
        var x: f32 = 0;
        if (t < 4800) {
            x = 0.4 * source.saw();
            x += 0.1 * noise.tick();
        }
        const release = t == 12000;
        var left: f32 = 0;
        var right: f32 = 0;
        switch (block) {
            0 => left = osc.sine(),
            1 => left = osc.saw(),
            2 => left = osc.square(),
            3 => left = osc.triangle(),
            4 => {
                if (release) adsr.off();
                left = adsr.tick();
            },
            5 => left = hf.pipe(x, .{&onepole}),
            6 => left = dcblock.tick(x + 0.2),
            7...13 => left = biquad.tick(x),
            14 => left = svf.tick(x),
            15 => {
                _ = svf.tick(x);
                left = svf.band;
            },
            16 => {
                _ = svf.tick(x);
                left = svf.high;
            },
            17 => {
                delay.write(x);
                left = delay.read(1000.25);
                right = delay.tap(7);
            },
            18 => left = echo.tick(x),
            19 => {
                left = chorus.tick(x);
                right = chorus.right;
            },
            20 => left = pitch.tick(x),
            21 => left = hf.pipe(x, .{&drive}),
            22 => left = compressor.tick(x),
            23 => {
                left = prcrev.tick(x);
                right = prcrev.right;
            },
            24 => {
                left = jcrev.tick(x);
                right = jcrev.right;
            },
            25 => {
                left = nrev.tick(x);
                right = nrev.right;
            },
            26 => {
                left = freeverb.tick(x);
                right = freeverb.right;
            },
            27 => {
                if (release) pluck.noteOff();
                left = pluck.tick();
            },
            28 => {
                if (release) clarinet.noteOff();
                left = clarinet.tick();
            },
            29 => {
                if (release) flute.noteOff();
                left = flute.tick();
            },
            30 => left = ladder.tick(x),
            else => {},
        }
        output[0][i] = left;
        output[1][i] = right;
        t += 1;
    }
}
