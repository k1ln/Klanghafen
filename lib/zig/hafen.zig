//! Klanghafen's building blocks in Zig. The same blocks with the same numbers as
//! lib/c/hafen_lib.h; docs/library.md lists them.
//!
//!     const hf = @import("hafen");
//!     var osc: hf.Osc = .{};                       // blocks are globals: nothing allocates
//!     osc.init(sample_rate);                       // in hafen_prepare
//!     const x = hf.pipe(osc.saw(), .{ &filter, &reverb });
//!
//! The reverbs, chorus, pitch shifter and instruments are ports of the Synthesis ToolKit (STK)
//! by Perry R. Cook and Gary P. Scavone: lib/LICENSE-STK.txt.
const std = @import("std");
const tau: f32 = std.math.tau;
const pi: f32 = std.math.pi;

pub fn db(value: f32) f32 {
    return std.math.pow(f32, 10, value / 20.0);
}
pub fn noteHz(key: f32) f32 {
    return 440.0 * std.math.pow(f32, 2, (key - 69.0) / 12.0);
}

/// Sends a sample through effects, one after the other: pipe(x, .{ &filter, &reverb }).
pub fn pipe(x: f32, effects: anytype) f32 {
    var y = x;
    inline for (effects) |effect| y = effect.tick(y);
    return y;
}

/// White noise, -1..1, the same series every time.
pub const Noise = struct {
    state: u32 = 0,

    pub fn init(n: *Noise) void {
        n.state = 22222;
    }
    pub fn tick(n: *Noise) f32 {
        n.state = n.state *% 1664525 +% 1013904223;
        return @as(f32, @floatFromInt(@as(i32, @bitCast(n.state)))) / 2147483648.0;
    }
};

fn blep(at: f32, step: f32) f32 {
    var t = at;
    if (t < step) {
        t /= step;
        return t + t - t * t - 1.0;
    }
    if (t > 1.0 - step) {
        t = (t - 1.0) / step;
        return t * t + t + t + 1.0;
    }
    return 0.0;
}

/// Sine, and saw and square without aliasing (polyBLEP).
pub const Osc = struct {
    rate: f32 = 0,
    phase: f32 = 0,
    step: f32 = 0,

    pub fn init(o: *Osc, rate: f32) void {
        o.rate = rate;
        o.freq(440);
        o.clear();
    }
    pub fn freq(o: *Osc, hz: f32) void {
        o.step = hz / o.rate;
    }
    pub fn clear(o: *Osc) void {
        o.phase = 0;
    }
    fn advance(o: *Osc) void {
        o.phase += o.step;
        o.phase -= @floor(o.phase);
    }
    pub fn sine(o: *Osc) f32 {
        const y = @sin(tau * o.phase);
        o.advance();
        return y;
    }
    pub fn saw(o: *Osc) f32 {
        const y = 2.0 * o.phase - 1.0 - blep(o.phase, o.step);
        o.advance();
        return y;
    }
    pub fn square(o: *Osc) f32 {
        var half = o.phase + 0.5;
        half -= @floor(half);
        const naive: f32 = if (o.phase < 0.5) 1.0 else -1.0;
        const y = naive + blep(o.phase, o.step) - blep(half, o.step);
        o.advance();
        return y;
    }
    pub fn triangle(o: *Osc) f32 {
        const y = 1.0 - 4.0 * @abs(o.phase - 0.5);
        o.advance();
        return y;
    }
};

/// Envelope. Times in seconds, sustain 0..1.
pub const Adsr = struct {
    rate: f32 = 0,
    attack: f32 = 0,
    decay: f32 = 0,
    sustain: f32 = 0,
    release: f32 = 0,
    value: f32 = 0,
    fall: f32 = 0,
    stage: i32 = 0, // 0 idle, 1 attack, 2 decay, 3 sustain, 4 release

    pub fn init(e: *Adsr, rate: f32) void {
        e.rate = rate;
        e.set(0.005, 0.1, 0.7, 0.2);
        e.clear();
    }
    pub fn set(e: *Adsr, attack: f32, decay: f32, sustain: f32, release: f32) void {
        e.attack = attack;
        e.decay = decay;
        e.sustain = sustain;
        e.release = release;
    }
    pub fn clear(e: *Adsr) void {
        e.value = 0;
        e.stage = 0;
    }
    pub fn on(e: *Adsr) void {
        e.stage = 1;
    }
    pub fn off(e: *Adsr) void {
        if (e.stage != 0) {
            e.stage = 4;
            e.fall = e.value / @max(1.0, e.release * e.rate);
        }
    }
    pub fn active(e: *const Adsr) bool {
        return e.stage != 0;
    }
    pub fn tick(e: *Adsr) f32 {
        switch (e.stage) {
            1 => {
                e.value += 1.0 / @max(1.0, e.attack * e.rate);
                if (e.value >= 1.0) {
                    e.value = 1.0;
                    e.stage = 2;
                }
            },
            2 => {
                e.value -= (1.0 - e.sustain) / @max(1.0, e.decay * e.rate);
                if (e.value <= e.sustain) {
                    e.value = e.sustain;
                    e.stage = 3;
                }
            },
            3 => e.value = e.sustain,
            4 => {
                e.value -= e.fall;
                if (e.value <= 0.0) {
                    e.value = 0.0;
                    e.stage = 0;
                }
            },
            else => {},
        }
        return e.value;
    }
};

/// One pole lowpass; x - lowpass is a highpass.
pub const OnePole = struct {
    rate: f32 = 0,
    a: f32 = 0,
    y: f32 = 0,

    pub fn init(f: *OnePole, rate: f32) void {
        f.rate = rate;
        f.set(1000);
        f.clear();
    }
    pub fn set(f: *OnePole, hz: f32) void {
        f.a = @exp(-tau * hz / f.rate);
    }
    pub fn clear(f: *OnePole) void {
        f.y = 0;
    }
    pub fn tick(f: *OnePole, x: f32) f32 {
        f.y = (1.0 - f.a) * x + f.a * f.y;
        return f.y;
    }
};

pub const DcBlock = struct {
    x1: f32 = 0,
    y1: f32 = 0,

    pub fn init(f: *DcBlock) void {
        f.clear();
    }
    pub fn clear(f: *DcBlock) void {
        f.x1 = 0;
        f.y1 = 0;
    }
    pub fn tick(f: *DcBlock, x: f32) f32 {
        f.y1 = x - f.x1 + 0.995 * f.y1;
        f.x1 = x;
        return f.y1;
    }
};

pub const Kind = enum { lowpass, highpass, bandpass, notch, peak, lowshelf, highshelf };

/// Biquad, with the formulas of Robert Bristow-Johnson's audio EQ cookbook.
pub const Biquad = struct {
    rate: f32 = 0,
    b0: f32 = 0,
    b1: f32 = 0,
    b2: f32 = 0,
    a1: f32 = 0,
    a2: f32 = 0,
    x1: f32 = 0,
    x2: f32 = 0,
    y1: f32 = 0,
    y2: f32 = 0,

    pub fn init(f: *Biquad, rate: f32) void {
        f.rate = rate;
        f.set(.lowpass, 1000, 0.707, 0);
        f.clear();
    }
    /// q: resonance (0.707 is flat); gain_db: boost or cut of peak and the shelves.
    pub fn set(f: *Biquad, kind: Kind, hz: f32, q: f32, gain_db: f32) void {
        const w = tau * std.math.clamp(hz, 10.0, f.rate * 0.49) / f.rate;
        const cw = @cos(w);
        const sw = @sin(w);
        const alpha = sw / (2.0 * q);
        const a = std.math.pow(f32, 10, gain_db / 40.0);
        const s = 2.0 * @sqrt(a) * alpha;
        var a0 = 1.0 + alpha;
        var a1 = -2.0 * cw;
        var a2 = 1.0 - alpha;
        var b0: f32 = undefined;
        var b1: f32 = undefined;
        var b2: f32 = undefined;
        switch (kind) {
            .lowpass => {
                b0 = (1.0 - cw) / 2.0;
                b1 = 1.0 - cw;
                b2 = b0;
            },
            .highpass => {
                b0 = (1.0 + cw) / 2.0;
                b1 = -(1.0 + cw);
                b2 = b0;
            },
            .bandpass => {
                b0 = alpha;
                b1 = 0;
                b2 = -alpha;
            },
            .notch => {
                b0 = 1;
                b1 = -2.0 * cw;
                b2 = 1;
            },
            .peak => {
                b0 = 1.0 + alpha * a;
                b1 = -2.0 * cw;
                b2 = 1.0 - alpha * a;
                a0 = 1.0 + alpha / a;
                a2 = 1.0 - alpha / a;
            },
            .lowshelf => {
                b0 = a * ((a + 1.0) - (a - 1.0) * cw + s);
                b1 = 2.0 * a * ((a - 1.0) - (a + 1.0) * cw);
                b2 = a * ((a + 1.0) - (a - 1.0) * cw - s);
                a0 = (a + 1.0) + (a - 1.0) * cw + s;
                a1 = -2.0 * ((a - 1.0) + (a + 1.0) * cw);
                a2 = (a + 1.0) + (a - 1.0) * cw - s;
            },
            .highshelf => {
                b0 = a * ((a + 1.0) + (a - 1.0) * cw + s);
                b1 = -2.0 * a * ((a - 1.0) + (a + 1.0) * cw);
                b2 = a * ((a + 1.0) + (a - 1.0) * cw - s);
                a0 = (a + 1.0) - (a - 1.0) * cw + s;
                a1 = 2.0 * ((a - 1.0) - (a + 1.0) * cw);
                a2 = (a + 1.0) - (a - 1.0) * cw - s;
            },
        }
        f.b0 = b0 / a0;
        f.b1 = b1 / a0;
        f.b2 = b2 / a0;
        f.a1 = a1 / a0;
        f.a2 = a2 / a0;
    }
    pub fn clear(f: *Biquad) void {
        f.x1 = 0;
        f.x2 = 0;
        f.y1 = 0;
        f.y2 = 0;
    }
    pub fn tick(f: *Biquad, x: f32) f32 {
        const y = f.b0 * x + f.b1 * f.x1 + f.b2 * f.x2 - f.a1 * f.y1 - f.a2 * f.y2;
        f.x2 = f.x1;
        f.x1 = x;
        f.y2 = f.y1;
        f.y1 = y;
        return y;
    }
};

/// State variable filter (Andrew Simper): safe to sweep fast. tick returns the lowpass.
pub const Svf = struct {
    rate: f32 = 0,
    k: f32 = 0,
    a1: f32 = 0,
    a2: f32 = 0,
    a3: f32 = 0,
    ic1: f32 = 0,
    ic2: f32 = 0,
    low: f32 = 0,
    band: f32 = 0,
    high: f32 = 0,

    pub fn init(f: *Svf, rate: f32) void {
        f.rate = rate;
        f.set(1000, 0.707);
        f.clear();
    }
    pub fn set(f: *Svf, hz: f32, q: f32) void {
        const g = @tan(pi * std.math.clamp(hz, 10.0, f.rate * 0.49) / f.rate);
        f.k = 1.0 / q;
        f.a1 = 1.0 / (1.0 + g * (g + f.k));
        f.a2 = g * f.a1;
        f.a3 = g * f.a2;
    }
    pub fn clear(f: *Svf) void {
        f.ic1 = 0;
        f.ic2 = 0;
        f.low = 0;
        f.band = 0;
        f.high = 0;
    }
    pub fn tick(f: *Svf, x: f32) f32 {
        const v3 = x - f.ic2;
        const v1 = f.a1 * f.ic1 + f.a2 * v3;
        const v2 = f.ic2 + f.a2 * f.ic1 + f.a3 * v3;
        f.ic1 = 2.0 * v1 - f.ic1;
        f.ic2 = 2.0 * v2 - f.ic2;
        f.low = v2;
        f.band = v1;
        f.high = x - f.k * v1 - v2;
        return v2;
    }
};

/// Moog style ladder, 24 dB an octave (Stilson and Smith). Resonance 0..1 (near 1 it sings by
/// itself), drive 1 and up pushes the input into tanh.
pub const Ladder = struct {
    rate: f32 = 0,
    p: f32 = 0,
    k: f32 = 0,
    r: f32 = 0,
    drive: f32 = 0,
    scale: f32 = 0,
    prev: f32 = 0,
    oldx: f32 = 0,
    y: [4]f32 = .{ 0, 0, 0, 0 },
    old: [3]f32 = .{ 0, 0, 0 },

    pub fn init(f: *Ladder, rate: f32) void {
        f.rate = rate;
        f.set(1000, 0.3, 1);
        f.clear();
    }
    pub fn set(f: *Ladder, hz: f32, resonance: f32, drive_by: f32) void {
        const twice = f.rate * 2.0; // it runs at twice the rate
        const w = 2.0 * std.math.clamp(hz, 20.0, twice * 0.45) / twice;
        f.p = w * (1.8 - 0.8 * w);
        f.k = 2.0 * f.p - 1.0;
        const t = (1.0 - f.p) * 1.386249;
        const t2 = 12.0 + t * t;
        f.r = resonance * (t2 + 6.0 * t) / (t2 - 6.0 * t);
        f.drive = @max(drive_by, 0.001);
        f.scale = 1.0 / std.math.tanh(f.drive);
    }
    pub fn clear(f: *Ladder) void {
        f.prev = 0;
        f.oldx = 0;
        f.y = .{ 0, 0, 0, 0 };
        f.old = .{ 0, 0, 0 };
    }
    pub fn tick(f: *Ladder, x: f32) f32 {
        const driven = std.math.tanh(f.drive * x) * f.scale;
        var sum: f32 = 0;
        for ([_]f32{ 0.5, 1.0 }) |part| {
            const in = f.prev + (driven - f.prev) * part - f.r * f.y[3];
            f.y[0] = in * f.p + f.oldx * f.p - f.k * f.y[0];
            for (1..4) |i| f.y[i] = f.y[i - 1] * f.p + f.old[i - 1] * f.p - f.k * f.y[i];
            f.y[3] -= f.y[3] * f.y[3] * f.y[3] / 6.0;
            f.oldx = in;
            f.old = .{ f.y[0], f.y[1], f.y[2] };
            sum += f.y[3];
        }
        f.prev = driven;
        if (!(@abs(sum) < 1000.0)) { // it ran away
            f.clear();
            return 0;
        }
        return sum * 0.5;
    }
};

/// A delay line of n samples.
pub fn Delay(comptime n: usize) type {
    return struct {
        const Self = @This();
        data: [n]f32 = @splat(0),
        at: usize = 0,

        pub fn init(d: *Self) void {
            d.clear();
        }
        pub fn clear(d: *Self) void {
            @memset(&d.data, 0);
            d.at = 0;
        }
        pub fn write(d: *Self, x: f32) void {
            d.data[d.at] = x;
            d.at = if (d.at + 1 == n) 0 else d.at + 1;
        }
        /// The sample written `back` writes before the last one; 0 is the last. back below n.
        pub fn tap(d: *const Self, back: usize) f32 {
            const i = if (d.at >= back + 1) d.at - 1 - back else d.at + n - 1 - back;
            return d.data[i];
        }
        /// The same between two samples.
        pub fn read(d: *const Self, back: f32) f32 {
            const i: usize = @intFromFloat(back);
            const frac = back - @as(f32, @floatFromInt(i));
            return d.tap(i) * (1.0 - frac) + d.tap(i + 1) * frac;
        }
    };
}

const echo_size = 262144;

/// Echo, up to 5 seconds at 48 kHz. Time in seconds, feedback and mix 0..1.
pub const Echo = struct {
    rate: f32 = 0,
    time: f32 = 0,
    feedback: f32 = 0,
    mix: f32 = 0,
    line: Delay(echo_size) = .{},

    pub fn init(e: *Echo, rate: f32) void {
        e.rate = rate;
        e.clear();
        e.set(0.3, 0.35, 0.3);
    }
    pub fn set(e: *Echo, time: f32, feedback: f32, mix: f32) void {
        e.time = std.math.clamp(time * e.rate, 1.0, @as(f32, echo_size - 2));
        e.feedback = feedback;
        e.mix = mix;
    }
    pub fn clear(e: *Echo) void {
        e.line.clear();
    }
    pub fn tick(e: *Echo, x: f32) f32 {
        const wet = e.line.read(e.time - 1.0);
        e.line.write(x + wet * e.feedback);
        return x + (wet - x) * e.mix;
    }
};

const chorus_size = 16384;

/// Chorus (STK). Delay in milliseconds (up to 50), sweep speed in Hz, depth and mix 0..1.
pub const Chorus = struct {
    rate: f32 = 0,
    base: f32 = 0,
    depth: f32 = 0,
    mix: f32 = 0,
    right: f32 = 0,
    lfo: [2]Osc = @splat(.{}),
    line: [2]Delay(chorus_size) = @splat(.{}),

    pub fn init(c: *Chorus, rate: f32) void {
        c.rate = rate;
        for (&c.lfo) |*o| o.init(rate);
        for (&c.line) |*d| d.clear();
        c.set(20, 0.2, 0.05, 0.5);
        c.right = 0;
    }
    pub fn set(c: *Chorus, delay_ms: f32, speed: f32, depth: f32, mix: f32) void {
        c.base = std.math.clamp(delay_ms * 0.001 * c.rate, 2.0, @as(f32, chorus_size / 2));
        c.lfo[0].freq(speed);
        c.lfo[1].freq(speed * 1.1111);
        c.depth = depth;
        c.mix = mix;
    }
    pub fn clear(c: *Chorus) void {
        for (&c.lfo) |*o| o.clear();
        for (&c.line) |*d| d.clear();
        c.right = 0;
    }
    pub fn tick(c: *Chorus, x: f32) f32 {
        const left = c.base * 0.707 * (1.0 + c.depth * c.lfo[0].sine());
        const right = c.base * 0.5 * (1.0 - c.depth * c.lfo[1].sine());
        c.line[0].write(x);
        c.line[1].write(x);
        c.right = c.mix * (c.line[1].read(right) - x) + x;
        return c.mix * (c.line[0].read(left) - x) + x;
    }
};

const pitch_length = 5024;

/// Pitch shifter (STK): ratio 2 is an octave up, 0.5 an octave down.
pub const PitchShift = struct {
    step: f32 = 0,
    delay: f32 = 0,
    mix: f32 = 0,
    line: Delay(8192) = .{},

    pub fn init(p: *PitchShift, _: f32) void {
        p.delay = 0;
        p.clear();
        p.set(1.0, 0.5);
    }
    pub fn set(p: *PitchShift, ratio: f32, mix: f32) void {
        p.step = 1.0 - ratio;
        if (ratio == 1.0) p.delay = @as(f32, pitch_length / 2 + 12);
        p.mix = mix;
    }
    pub fn clear(p: *PitchShift) void {
        p.line.clear();
    }
    pub fn tick(p: *PitchShift, x: f32) f32 {
        const length: f32 = pitch_length;
        const half: f32 = pitch_length / 2;
        p.delay += p.step;
        while (p.delay >= length) p.delay -= length;
        while (p.delay < 0.0) p.delay += length;
        var other = p.delay + half;
        if (other >= length) other -= length;
        const fade = 0.5 * (@cos(@trunc(p.delay) * (tau / length)) + 1.0);
        const fade_other = 0.5 * (@cos(@trunc(other) * (tau / length)) + 1.0);
        const tap = p.line.tap(@intFromFloat(other));
        p.line.write(x);
        const wet = fade * tap + fade_other * p.line.read(p.delay);
        return p.mix * wet + (1.0 - p.mix) * x;
    }
};

/// Soft clipping: amount 0 changes nothing, 1 is heavy.
pub fn drive(x: f32, amount: f32) f32 {
    const gain = 1.0 + amount * amount * 30.0;
    return gain * x / (1.0 + (gain - 1.0) * @abs(x));
}

/// The same as an effect, for pipe.
pub const Drive = struct {
    amount: f32 = 0,
    pub fn tick(d: *const Drive, x: f32) f32 {
        return drive(x, d.amount);
    }
};

/// Threshold in dB, ratio like 4 (to 1), attack and release in seconds. gain is what it applies.
pub const Compressor = struct {
    rate: f32 = 0,
    threshold: f32 = 0,
    ratio: f32 = 0,
    attack: f32 = 0,
    release: f32 = 0,
    level: f32 = 0,
    gain: f32 = 0,

    pub fn init(c: *Compressor, rate: f32) void {
        c.rate = rate;
        c.set(-18, 4, 0.005, 0.1);
        c.clear();
    }
    pub fn set(c: *Compressor, threshold: f32, ratio: f32, attack: f32, release: f32) void {
        c.threshold = threshold;
        c.ratio = ratio;
        c.attack = @exp(-1.0 / @max(1.0, attack * c.rate));
        c.release = @exp(-1.0 / @max(1.0, release * c.rate));
    }
    pub fn clear(c: *Compressor) void {
        c.level = 0;
        c.gain = 1;
    }
    /// sidechain: what it listens to, the signal itself or another one.
    pub fn key(c: *Compressor, x: f32, sidechain: f32) f32 {
        const in = @abs(sidechain);
        const keep = if (in > c.level) c.attack else c.release;
        c.level = keep * c.level + (1.0 - keep) * in;
        const over = 20.0 * std.math.log10(c.level + 1e-9) - c.threshold;
        c.gain = if (over > 0.0) db(over * (1.0 / c.ratio - 1.0)) else 1.0;
        return x * c.gain;
    }
    pub fn tick(c: *Compressor, x: f32) f32 {
        return c.key(x, x);
    }
};

fn isPrime(n: usize) bool {
    if (n % 2 == 0) return n == 2;
    var i: usize = 3;
    while (i * i <= n) : (i += 2)
        if (n % i == 0) return false;
    return true;
}
// A line length for this sample rate: STK takes the next odd prime.
fn primeLength(length: usize, scale: f32, most: usize) usize {
    var n: usize = @intFromFloat(@floor(scale * @as(f32, @floatFromInt(length))));
    if (n % 2 == 0) n += 1;
    while (!isPrime(n)) n += 2;
    return @min(n, most);
}
// One allpass of the Schroeder reverbs.
fn allpass(line: anytype, length: usize, x: f32) f32 {
    const delayed = line.tap(length);
    const fed = 0.7 * delayed + x;
    line.write(fed);
    return -(0.7 * fed) + delayed;
}
fn combGain(length: usize, t60: f32, rate: f32) f32 {
    return std.math.pow(f32, 10, -3.0 * @as(f32, @floatFromInt(length)) / (t60 * rate));
}

/// PRCRev (Perry R. Cook): the cheapest reverb. t60: seconds until the tail is 60 dB down.
pub const PrcRev = struct {
    rate: f32 = 0,
    mix: f32 = 0,
    right: f32 = 0,
    length: [4]usize = @splat(0),
    comb: [2]f32 = @splat(0),
    allpasses: [2]Delay(4096) = @splat(.{}),
    combs: [2]Delay(10240) = @splat(.{}),

    pub fn init(r: *PrcRev, rate: f32) void {
        const lengths = [4]usize{ 341, 613, 1557, 2137 };
        r.rate = rate;
        for (&r.length, lengths, 0..) |*length, base, i| {
            const most: usize = if (i < 2) 4094 else 10238;
            length.* = if (rate == 44100) base else primeLength(base, rate / 44100.0, most);
        }
        r.clear();
        r.set(1.0, 0.3);
    }
    pub fn set(r: *PrcRev, t60: f32, mix: f32) void {
        for (&r.comb, 0..) |*comb, i| comb.* = combGain(r.length[i + 2], t60, r.rate);
        r.mix = mix;
    }
    pub fn clear(r: *PrcRev) void {
        for (&r.allpasses) |*d| d.clear();
        for (&r.combs) |*d| d.clear();
        r.right = 0;
    }
    pub fn tick(r: *PrcRev, x: f32) f32 {
        const a = allpass(&r.allpasses[0], r.length[0], x);
        const b = allpass(&r.allpasses[1], r.length[1], a);
        var out: [2]f32 = undefined;
        for (&out, &r.combs, 0..) |*side, *line, i| {
            const length = r.length[i + 2];
            line.write(b + r.comb[i] * line.tap(length));
            side.* = r.mix * line.tap(length) + (1.0 - r.mix) * x;
        }
        r.right = out[1];
        return out[0];
    }
};

/// JCRev (John Chowning): three allpasses, four damped combs.
pub const JcRev = struct {
    rate: f32 = 0,
    mix: f32 = 0,
    right: f32 = 0,
    length: [9]usize = @splat(0),
    comb: [4]f32 = @splat(0),
    damp: [4]f32 = @splat(0),
    combs: [4]Delay(8192) = @splat(.{}),
    allpasses: [3]Delay(2048) = @splat(.{}),
    outs: [2]Delay(1024) = @splat(.{}),

    pub fn init(r: *JcRev, rate: f32) void {
        const lengths = [9]usize{ 1116, 1356, 1422, 1617, 225, 341, 441, 211, 179 };
        r.rate = rate;
        for (&r.length, lengths, 0..) |*length, base, i| {
            const size: usize = if (i < 4) 8192 else if (i < 7) 2048 else 1024;
            length.* = if (rate == 44100) base else primeLength(base, rate / 44100.0, size - 2);
        }
        r.clear();
        r.set(1.0, 0.3);
    }
    pub fn set(r: *JcRev, t60: f32, mix: f32) void {
        for (&r.comb, 0..) |*comb, i| comb.* = combGain(r.length[i], t60, r.rate);
        r.mix = mix;
    }
    pub fn clear(r: *JcRev) void {
        for (&r.combs) |*d| d.clear();
        for (&r.allpasses) |*d| d.clear();
        for (&r.outs) |*d| d.clear();
        r.damp = @splat(0);
        r.right = 0;
    }
    pub fn tick(r: *JcRev, x: f32) f32 {
        var a = x;
        for (&r.allpasses, 0..) |*line, i| a = allpass(line, r.length[i + 4], a);
        var sum: f32 = 0;
        for (&r.combs, 0..) |*line, i| {
            // The damping: a one pole lowpass with its pole at 0.2.
            r.damp[i] = 0.8 * (r.comb[i] * line.tap(r.length[i])) + 0.2 * r.damp[i];
            const fed = a + r.damp[i];
            line.write(fed);
            sum += fed;
        }
        r.outs[0].write(sum);
        r.outs[1].write(sum);
        const dry = (1.0 - r.mix) * x;
        r.right = 0.7 * (r.mix * r.outs[1].tap(r.length[8]) + dry);
        return 0.7 * (r.mix * r.outs[0].tap(r.length[7]) + dry);
    }
};

/// NRev: six combs, then allpasses. Denser than the two above.
pub const NRev = struct {
    rate: f32 = 0,
    mix: f32 = 0,
    right: f32 = 0,
    lowpass: f32 = 0,
    length: [14]usize = @splat(0),
    comb: [6]f32 = @splat(0),
    combs: [6]Delay(18432) = @splat(.{}),
    allpasses: [8]Delay(4096) = @splat(.{}),

    pub fn init(r: *NRev, rate: f32) void {
        const lengths = [14]usize{ 1433, 1601, 1867, 2053, 2251, 2399, 347, 113, 37, 59, 53, 43, 37, 29 };
        r.rate = rate;
        for (&r.length, lengths, 0..) |*length, base, i| {
            const size: usize = if (i < 6) 18432 else 4096;
            length.* = primeLength(base, rate / 25641.0, size - 2);
        }
        r.clear();
        r.set(1.0, 0.3);
    }
    pub fn set(r: *NRev, t60: f32, mix: f32) void {
        for (&r.comb, 0..) |*comb, i| comb.* = combGain(r.length[i], t60, r.rate);
        r.mix = mix;
    }
    pub fn clear(r: *NRev) void {
        for (&r.combs) |*d| d.clear();
        for (&r.allpasses) |*d| d.clear();
        r.lowpass = 0;
        r.right = 0;
    }
    pub fn tick(r: *NRev, x: f32) f32 {
        var sum: f32 = 0;
        for (&r.combs, 0..) |*line, i| {
            line.write(x + r.comb[i] * line.tap(r.length[i]));
            sum += line.tap(r.length[i]);
        }
        for (0..3) |i| sum = allpass(&r.allpasses[i], r.length[i + 6], sum);
        r.lowpass = 0.7 * r.lowpass + 0.3 * sum;
        const a = allpass(&r.allpasses[3], r.length[9], r.lowpass);
        const left = allpass(&r.allpasses[4], r.length[10], a);
        const right = allpass(&r.allpasses[5], r.length[11], a);
        const dry = (1.0 - r.mix) * x;
        r.right = r.mix * right + dry;
        return r.mix * left + dry;
    }
};

/// Freeverb (Jezar at Dreampoint, public domain), as in STK. room, damp and mix 0..1.
pub const Freeverb = struct {
    room: f32 = 0,
    damp: f32 = 0,
    dry: f32 = 0,
    wet: f32 = 0,
    right: f32 = 0,
    length: [24]usize = @splat(0),
    low: [16]f32 = @splat(0),
    combs: [16]Delay(8192) = @splat(.{}),
    allpasses: [8]Delay(4096) = @splat(.{}),

    pub fn init(r: *Freeverb, rate: f32) void {
        const comb_lengths = [8]usize{ 1617, 1557, 1491, 1422, 1356, 1277, 1188, 1116 };
        const allpass_lengths = [4]usize{ 225, 556, 441, 341 };
        const scale = rate / 44100.0;
        for (&r.length, 0..) |*length, i| {
            const comb = i < 16;
            const size: usize = if (comb) 8192 else 4096;
            const base = if (comb) comb_lengths[i % 8] else allpass_lengths[i % 4];
            const spread: usize = if ((comb and i >= 8) or i >= 20) 23 else 0;
            const scaled: usize = @intFromFloat(@floor(scale * @as(f32, @floatFromInt(base))));
            length.* = @min(scaled + spread, size - 2);
        }
        r.clear();
        r.set(0.75, 0.25, 0.3);
    }
    pub fn set(r: *Freeverb, room: f32, damp: f32, mix: f32) void {
        var wet = 3.0 * mix;
        var dry = 2.0 * (1.0 - mix);
        wet /= wet + dry;
        dry /= wet + dry;
        r.wet = wet;
        r.dry = dry;
        r.room = room * 0.28 + 0.7;
        r.damp = damp * 0.4;
    }
    pub fn clear(r: *Freeverb) void {
        for (&r.combs) |*d| d.clear();
        for (&r.allpasses) |*d| d.clear();
        r.low = @splat(0);
        r.right = 0;
    }
    pub fn tick(r: *Freeverb, x: f32) f32 {
        const in = (x + x) * 0.015;
        var out: [2]f32 = @splat(0);
        for (&r.combs, 0..) |*line, i| {
            r.low[i] = (1.0 - r.damp) * line.tap(r.length[i] - 1) + r.damp * r.low[i];
            const fed = in + r.room * r.low[i];
            line.write(fed);
            out[i / 8] += fed;
        }
        for (&r.allpasses, 0..) |*line, i| {
            const side = &out[i / 4];
            const delayed = line.tap(r.length[i + 16] - 1);
            const fed = side.* + 0.5 * delayed;
            line.write(fed);
            side.* = -fed + 1.5 * delayed;
        }
        r.right = out[1] * r.wet + x * r.dry;
        return out[0] * r.wet + x * r.dry;
    }
};

const pluck_size = 8192;

/// Plucked string (Karplus-Strong, STK), down to 40 Hz.
pub const Pluck = struct {
    rate: f32 = 0,
    gain: f32 = 0,
    coeff: f32 = 0,
    ap_out: f32 = 0,
    zero: f32 = 0,
    lag: usize = 0,
    noise: Noise = .{},
    line: Delay(pluck_size) = .{},

    pub fn init(p: *Pluck, rate: f32) void {
        p.rate = rate;
        p.gain = 0;
        p.coeff = 0;
        p.lag = 1;
        p.noise.init();
        p.clear();
    }
    pub fn clear(p: *Pluck) void {
        p.line.clear();
        p.ap_out = 0;
        p.zero = 0;
    }
    // An allpass interpolated delay of lag samples plus a fraction.
    fn string(p: *Pluck, x: f32) f32 {
        p.line.write(x);
        p.ap_out = p.coeff * (p.line.tap(p.lag) - p.ap_out) + p.line.tap(p.lag + 1);
        return p.ap_out;
    }
    pub fn noteOn(p: *Pluck, hz: f32, velocity: f32) void {
        // The loop is the line, the filter (half a sample) and one sample of feedback.
        const length = std.math.clamp(p.rate / hz - 1.5, 1.5, @as(f32, pluck_size - 4));
        p.lag = @intFromFloat(length - 0.5);
        const frac = length - @as(f32, @floatFromInt(p.lag));
        p.coeff = (1.0 - frac) / (1.0 + frac);
        p.gain = 0.995 + hz * 0.000005;
        if (p.gain >= 1.0) p.gain = 0.99999;
        const pole = 0.999 - velocity * 0.15;
        var pick: f32 = 0;
        var i: usize = 0;
        while (@as(f32, @floatFromInt(i)) < length) : (i += 1) { // one period of filtered noise
            pick = (1.0 - pole) * (velocity * 0.5 * p.noise.tick()) + pole * pick;
            _ = p.string(0.6 * p.ap_out + pick);
        }
    }
    pub fn noteOff(p: *Pluck) void {
        p.gain = 0.5;
    }
    pub fn tick(p: *Pluck) f32 {
        const in = p.ap_out * p.gain;
        const filtered = 0.5 * in + 0.5 * p.zero;
        p.zero = in;
        return 3.0 * p.string(filtered);
    }
};

const clarinet_size = 4096;

/// Clarinet (STK): a reed and a tube.
pub const Clarinet = struct {
    rate: f32 = 0,
    length: f32 = 0,
    value: f32 = 0,
    target: f32 = 0,
    speed: f32 = 0,
    out_gain: f32 = 0,
    zero: f32 = 0,
    last: f32 = 0,
    noise: Noise = .{},
    vibrato: Osc = .{},
    bore: Delay(clarinet_size) = .{},

    pub fn init(c: *Clarinet, rate: f32) void {
        c.rate = rate;
        c.length = 100;
        c.speed = 0.001;
        c.out_gain = 1;
        c.noise.init();
        c.vibrato.init(rate);
        c.vibrato.freq(5.735);
        c.clear();
    }
    pub fn clear(c: *Clarinet) void {
        c.bore.clear();
        c.vibrato.clear();
        c.value = 0;
        c.target = 0;
        c.zero = 0;
        c.last = 0;
    }
    pub fn noteOn(c: *Clarinet, hz: f32, velocity: f32) void {
        c.length = std.math.clamp(c.rate / hz * 0.5 - 0.5 - 1.0, 1.0, @as(f32, clarinet_size - 3));
        c.target = 0.55 + velocity * 0.3;
        c.speed = velocity * 0.005;
        c.out_gain = velocity + 0.001;
    }
    pub fn noteOff(c: *Clarinet) void {
        c.target = 0;
        c.speed = 0.005;
    }
    pub fn tick(c: *Clarinet) f32 {
        c.value = if (c.value < c.target) @min(c.value + c.speed, c.target) else @max(c.value - c.speed, c.target);
        var breath = c.value;
        breath += breath * 0.2 * c.noise.tick();
        breath += breath * 0.1 * c.vibrato.sine();
        const back = 0.5 * c.last + 0.5 * c.zero;
        c.zero = c.last;
        const difference = -0.95 * back - breath;
        const reed = std.math.clamp(0.7 - 0.3 * difference, -1.0, 1.0);
        c.bore.write(breath + difference * reed);
        c.last = c.bore.read(c.length);
        return c.last * c.out_gain;
    }
};

const flute_size = 8192;

/// Flute (STK): a jet of air and a tube, down to 40 Hz. It plays a little sharp.
pub const Flute = struct {
    rate: f32 = 0,
    bore_length: f32 = 0,
    jet_length: f32 = 0,
    pole: f32 = 0,
    lowpass: f32 = 0,
    dc_in: f32 = 0,
    dc_out: f32 = 0,
    last: f32 = 0,
    value: f32 = 0,
    target: f32 = 0,
    attack: f32 = 0,
    decay_step: f32 = 0,
    release: f32 = 0,
    pressure: f32 = 0,
    out_gain: f32 = 0,
    stage: i32 = 0,
    noise: Noise = .{},
    vibrato: Osc = .{},
    bore: Delay(flute_size) = .{},
    jet: Delay(flute_size) = .{},

    pub fn init(f: *Flute, rate: f32) void {
        f.rate = rate;
        f.bore_length = 100;
        f.jet_length = 32;
        f.pole = 0.7 - 0.1 * 22050.0 / rate;
        f.attack = 0.001;
        f.decay_step = 0.2 / (0.01 * rate);
        f.release = 0.001;
        f.pressure = 0;
        f.out_gain = 1;
        f.noise.init();
        f.vibrato.init(rate);
        f.vibrato.freq(5.925);
        f.clear();
    }
    pub fn clear(f: *Flute) void {
        f.bore.clear();
        f.jet.clear();
        f.vibrato.clear();
        f.lowpass = 0;
        f.dc_in = 0;
        f.dc_out = 0;
        f.last = 0;
        f.value = 0;
        f.target = 0;
        f.stage = 0;
    }
    pub fn noteOn(f: *Flute, hz: f32, velocity: f32) void {
        const tube = hz * 0.66666;
        const w = tau * tube / f.rate;
        const phase_delay = std.math.atan2(f.pole * @sin(w), 1.0 - f.pole * @cos(w)) / w;
        f.bore_length = std.math.clamp(f.rate / tube - phase_delay - 1.0, 1.0, @as(f32, flute_size - 3));
        f.jet_length = f.bore_length * 0.32;
        f.pressure = (1.1 + velocity * 0.2) / 0.8;
        f.attack = velocity * 0.02;
        f.out_gain = velocity + 0.001;
        f.target = 1;
        f.stage = 1;
    }
    pub fn noteOff(f: *Flute) void {
        f.release = 0.01;
        f.target = 0;
        f.stage = 4;
    }
    pub fn tick(f: *Flute) f32 {
        switch (f.stage) {
            1 => {
                f.value += f.attack;
                if (f.value >= f.target) {
                    f.value = f.target;
                    f.target = 0.8;
                    f.stage = 2;
                }
            },
            2 => f.value = @max(f.value - f.decay_step, f.target),
            4 => {
                f.value -= f.release;
                if (f.value <= 0) {
                    f.value = 0;
                    f.stage = 0;
                }
            },
            else => {},
        }
        var breath = f.pressure * f.value;
        const noise = 0.15 * f.noise.tick();
        breath += breath * (noise + 0.05 * f.vibrato.sine());
        f.lowpass = (1.0 - f.pole) * f.last + f.pole * f.lowpass;
        const reflected = -f.lowpass;
        f.jet.write(breath - 0.5 * reflected);
        const jet = f.jet.read(f.jet_length);
        const table = std.math.clamp(jet * (jet * jet - 1.0), -1.0, 1.0);
        f.dc_out = table - f.dc_in + 0.99 * f.dc_out;
        f.dc_in = table;
        f.bore.write(f.dc_out + 0.5 * reflected);
        f.last = f.bore.read(f.bore_length);
        return 0.3 * f.last * f.out_gain;
    }
};
