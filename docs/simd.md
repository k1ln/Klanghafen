# SIMD

Every language is compiled with WebAssembly SIMD on: four floats in one instruction. Wasmtime,
the browser preview and WebCLAP hosts all run it. On x86 the computer needs SSE4.1 (2008 on).

The compiler does little with it unasked: filters and feedback loops go sample by sample, and
it cannot run those four at a time. The code has to be written for it. Reverbs gain the most,
because their delay lines are independent of each other within a sample. Measured with a 16 line
network in Wasmtime on an Apple Silicon Mac, per stereo frame:

| | ns |
|---|---|
| One line after another, no SIMD | 39 |
| One line after another, SIMD on | 32 |
| Four lines at a time, SIMD on | 9 |

Go (TinyGo) has no vector type. Faust writes its own loops, so there is nothing to do by hand.

## Writing a reverb

This is for a reverb you write yourself. The library's reverbs (PRCRev, JCRev, NRev, FreeVerb)
work one line after another: use one when its particular sound is asked for.

- Build the tail as a feedback delay network of 8 or 16 lines, handled in groups of four, as
  in the code below. No loop over single lines in the tank.
- Keep one frame of all lines side by side in memory: a write is then one vector store. The
  reads are at different delays, so they stay four single loads put into one vector.
- Damping, feedback gain and mixing work on whole vectors.
- Work out gains and lengths when a parameter or the sample rate changes, never for every sample.
- The lengths below are for 48 kHz. Scale them by sample_rate / 48000, and make the lines long
  enough for the largest size at 192 kHz (a power of two).
- Clear the tank and the damping filters in hafen_prepare and hafen_reset.
- The tank alone sounds thin. Feed it through a few allpass diffusers, add a pre-delay, and move
  the read positions slowly (interpolated) against metallic ringing.

## C and C++

```c
typedef float Quad __attribute__((vector_size(16))); /* four delay lines in one value */
#define TANK_SIZE 16384                              /* power of two, longer than any line */
static float tank[TANK_SIZE][8];                     /* one frame of all eight lines side by side */
static const int tankLength[8] = {1423, 1667, 1871, 2053, 2251, 2399, 2617, 2797}; /* at 48 kHz */
static Quad tankLow[2], tankGain[2];                 /* damping filters and feedback, four each */
static int tankAt;

/* Four lines, each at its own delay. */
static inline Quad tankRead(int first) {
    return (Quad) {tank[(tankAt - tankLength[first]) & (TANK_SIZE - 1)][first],
                   tank[(tankAt - tankLength[first + 1]) & (TANK_SIZE - 1)][first + 1],
                   tank[(tankAt - tankLength[first + 2]) & (TANK_SIZE - 1)][first + 2],
                   tank[(tankAt - tankLength[first + 3]) & (TANK_SIZE - 1)][first + 3]};
}

/* One sample. damp 0..0.95. tankGain[line / 4][line % 4] = powf(0.001f, tankLength[line] / (seconds * 48000)). */
static inline void tankTick(float inL, float inR, float damp, float *outL, float *outR) {
    Quad a = tankRead(0), b = tankRead(4);
    tankLow[0] = a + (tankLow[0] - a) * damp;
    tankLow[1] = b + (tankLow[1] - b) * damp;
    a = tankLow[0] * tankGain[0];
    b = tankLow[1] * tankGain[1];
    Quad s = a + b;
    float share = 0.25f * (s[0] + s[1] + s[2] + s[3]); /* every line feeds every line, lossless */
    Quad writeA = a + (inL - share), writeB = b + (inR - share);
    __builtin_memcpy(&tank[tankAt][0], &writeA, 16);
    __builtin_memcpy(&tank[tankAt][4], &writeB, 16);
    tankAt = (tankAt + 1) & (TANK_SIZE - 1);
    *outL = a[0] - a[1] + a[2] - a[3];
    *outR = b[0] - b[1] + b[2] - b[3];
}
```

## Rust

```rust
type Quad = [f32; 4]; // four delay lines in one value; the compiler makes SIMD of it
#[inline(always)]
fn each(f: impl Fn(usize) -> f32) -> Quad { [f(0), f(1), f(2), f(3)] }

const TANK_SIZE: usize = 16384; // power of two, longer than any line
const TANK_LENGTH: [usize; 8] = [1423, 1667, 1871, 2053, 2251, 2399, 2617, 2797]; // at 48 kHz

struct Tank {
    lines: [[f32; 8]; TANK_SIZE], // one frame of all eight lines side by side
    low: [Quad; 2],               // damping filters, four each
    gain: [Quad; 2],              // feedback: 0.001f32.powf(length / (seconds * 48000.0)) per line
    at: usize,
}

impl Tank {
    // Four lines, each at its own delay.
    #[inline(always)]
    fn read(&self, first: usize) -> Quad {
        each(|i| self.lines[(self.at + TANK_SIZE - TANK_LENGTH[first + i]) & (TANK_SIZE - 1)][first + i])
    }

    // One sample. damp 0..0.95.
    #[inline(always)]
    fn tick(&mut self, in_l: f32, in_r: f32, damp: f32) -> (f32, f32) {
        let (a, b) = (self.read(0), self.read(4));
        let low = self.low;
        self.low[0] = each(|i| a[i] + (low[0][i] - a[i]) * damp);
        self.low[1] = each(|i| b[i] + (low[1][i] - b[i]) * damp);
        let a = each(|i| self.low[0][i] * self.gain[0][i]);
        let b = each(|i| self.low[1][i] * self.gain[1][i]);
        let s = each(|i| a[i] + b[i]);
        let share = 0.25 * (s[0] + s[1] + s[2] + s[3]); // every line feeds every line, lossless
        let write_a = each(|i| a[i] + (in_l - share));
        let write_b = each(|i| b[i] + (in_r - share));
        let frame = &mut self.lines[self.at];
        frame[..4].copy_from_slice(&write_a);
        frame[4..].copy_from_slice(&write_b);
        self.at = (self.at + 1) & (TANK_SIZE - 1);
        (a[0] - a[1] + a[2] - a[3], b[0] - b[1] + b[2] - b[3])
    }
}
```

## Zig

```zig
const Quad = @Vector(4, f32); // four delay lines in one value
const tank_size = 16384; // power of two, longer than any line
var tank: [tank_size][8]f32 = undefined; // one frame of all eight lines side by side
const tank_length = [8]usize{ 1423, 1667, 1871, 2053, 2251, 2399, 2617, 2797 }; // at 48 kHz
var tank_low: [2]Quad = .{ @splat(0), @splat(0) };
var tank_gain: [2]Quad = .{ @splat(0), @splat(0) };
var tank_at: usize = 0;

// Four lines, each at its own delay.
inline fn tankRead(comptime first: usize) Quad {
    var out: Quad = undefined;
    inline for (0..4) |i| out[i] = tank[(tank_at +% tank_size - tank_length[first + i]) & (tank_size - 1)][first + i];
    return out;
}

// One sample. damp 0..0.95. A line's gain: pow(0.001, tank_length[line] / (seconds * 48000)). A vector takes no
// index known only at run time: fill a [8]f32, then tank_gain = .{ g[0..4].*, g[4..8].* };
inline fn tankTick(in_l: f32, in_r: f32, damp: f32, out_l: *f32, out_r: *f32) void {
    var a = tankRead(0);
    var b = tankRead(4);
    tank_low[0] = a + (tank_low[0] - a) * @as(Quad, @splat(damp));
    tank_low[1] = b + (tank_low[1] - b) * @as(Quad, @splat(damp));
    a = tank_low[0] * tank_gain[0];
    b = tank_low[1] * tank_gain[1];
    const share = 0.25 * @reduce(.Add, a + b); // every line feeds every line, lossless
    tank[tank_at][0..4].* = a + @as(Quad, @splat(in_l - share));
    tank[tank_at][4..8].* = b + @as(Quad, @splat(in_r - share));
    tank_at = (tank_at + 1) & (tank_size - 1);
    out_l.* = a[0] - a[1] + a[2] - a[3];
    out_r.* = b[0] - b[1] + b[2] - b[3];
}
```

## D

```d
import core.simd : float4;
import core.stdc.math : powf;
// float4: four delay lines in one value
enum TANK_SIZE = 16384; // power of two, longer than any line
__gshared float[8][TANK_SIZE] tank = 0; // one frame of all eight lines side by side
immutable int[8] tankLength = [1423, 1667, 1871, 2053, 2251, 2399, 2617, 2797]; // at 48 kHz
__gshared float4[2] tankLow = 0, tankGain = 0; // damping filters and feedback, four each
__gshared int tankAt;

// Four lines, each at its own delay.
pragma(inline, true) float4 tankRead(int first) {
    float4 v = void;
    foreach (i; 0 .. 4)
        v.ptr[i] = tank.ptr[(tankAt - tankLength.ptr[first + i]) & (TANK_SIZE - 1)].ptr[first + i];
    return v;
}

// One sample. damp 0..0.95. tankGain[line / 4].ptr[line % 4] = powf(0.001f, tankLength[line] / (seconds * 48000)).
pragma(inline, true) void tankTick(float inL, float inR, float damp, float* outL, float* outR) {
    float4 a = tankRead(0), b = tankRead(4);
    tankLow[0] = a + (tankLow[0] - a) * damp;
    tankLow[1] = b + (tankLow[1] - b) * damp;
    a = tankLow[0] * tankGain[0];
    b = tankLow[1] * tankGain[1];
    const float4 s = a + b;
    const float share = 0.25f * (s.array[0] + s.array[1] + s.array[2] + s.array[3]); // lossless
    const float4 writeA = a + (inL - share), writeB = b + (inR - share);
    tank.ptr[tankAt][0 .. 4] = writeA.array[];
    tank.ptr[tankAt][4 .. 8] = writeB.array[];
    tankAt = (tankAt + 1) & (TANK_SIZE - 1);
    *outL = a.array[0] - a.array[1] + a.array[2] - a.array[3];
    *outR = b.array[0] - b.array[1] + b.array[2] - b.array[3];
}
```

## Nim

```nim
import math
type Quad = array[4, float32]   # four delay lines in one value; the compiler makes SIMD of it
const tankSize = 16384          # power of two, longer than any line
const tankLength = [1423, 1667, 1871, 2053, 2251, 2399, 2617, 2797]  # at 48 kHz
var tank: array[tankSize, array[8, float32]]  # one frame of all eight lines side by side
var tankLow, tankGain: array[2, Quad]         # damping filters and feedback, four each
var tankAt: int

template each(body: untyped): Quad =
  var r {.noinit.}: Quad
  for i {.inject.} in 0 .. 3: r[i] = body
  r

# Four lines, each at its own delay.
proc tankRead(first: int): Quad {.inline.} =
  each(tank[(tankAt - tankLength[first + i]) and (tankSize - 1)][first + i])

# One sample. damp 0..0.95. tankGain[line div 4][line mod 4] = pow(0.001, tankLength[line] / (seconds * 48000))
proc tankTick(inL, inR, damp: float32; outL, outR: var float32) {.inline.} =
  var a = tankRead(0)
  var b = tankRead(4)
  tankLow[0] = each(a[i] + (tankLow[0][i] - a[i]) * damp)
  tankLow[1] = each(b[i] + (tankLow[1][i] - b[i]) * damp)
  a = each(tankLow[0][i] * tankGain[0][i])
  b = each(tankLow[1][i] * tankGain[1][i])
  let s: Quad = each(a[i] + b[i])
  let share = 0.25'f32 * (s[0] + s[1] + s[2] + s[3])  # every line feeds every line, lossless
  for i in 0 .. 3:
    tank[tankAt][i] = a[i] + (inL - share)
    tank[tankAt][i + 4] = b[i] + (inR - share)
  tankAt = (tankAt + 1) and (tankSize - 1)
  outL = a[0] - a[1] + a[2] - a[3]
  outR = b[0] - b[1] + b[2] - b[3]
```

## AssemblyScript

```ts
// v128: four delay lines in one value
const TANK_SIZE: i32 = 16384; // power of two, longer than any line
const tank = new StaticArray<f32>(TANK_SIZE * 8); // one frame of all eight lines side by side
const tankLength: StaticArray<i32> = [1423, 1667, 1871, 2053, 2251, 2399, 2617, 2797]; // at 48 kHz
let tankLowA = f32x4.splat(0), tankLowB = f32x4.splat(0); // damping filters
let tankGainA = f32x4.splat(0), tankGainB = f32x4.splat(0); // feedback per line, set in init
let tankAt: i32 = 0;
let tankL: f32 = 0, tankR: f32 = 0; // the output of tankTick

@inline function tankLine(i: i32): f32 {
  return unchecked(tank[((tankAt - tankLength[i]) & (TANK_SIZE - 1)) * 8 + i]);
}

// Four lines, each at its own delay.
@inline function tankRead(first: i32): v128 {
  let v = f32x4.splat(tankLine(first));
  v = f32x4.replace_lane(v, 1, tankLine(first + 1));
  v = f32x4.replace_lane(v, 2, tankLine(first + 2));
  return f32x4.replace_lane(v, 3, tankLine(first + 3));
}

@inline function tankSigned(v: v128): f32 {
  return f32x4.extract_lane(v, 0) - f32x4.extract_lane(v, 1) + f32x4.extract_lane(v, 2) - f32x4.extract_lane(v, 3);
}

// One sample. damp 0..0.95. Gain of a line: Mathf.pow(0.001, length / (seconds * 48000)).
@inline function tankTick(inL: f32, inR: f32, damp: f32): void {
  let a = tankRead(0), b = tankRead(4);
  const d = f32x4.splat(damp);
  tankLowA = f32x4.add(a, f32x4.mul(f32x4.sub(tankLowA, a), d));
  tankLowB = f32x4.add(b, f32x4.mul(f32x4.sub(tankLowB, b), d));
  a = f32x4.mul(tankLowA, tankGainA);
  b = f32x4.mul(tankLowB, tankGainB);
  const s = f32x4.add(a, b);
  const share: f32 = 0.25 * (f32x4.extract_lane(s, 0) + f32x4.extract_lane(s, 1)
    + f32x4.extract_lane(s, 2) + f32x4.extract_lane(s, 3)); // every line feeds every line, lossless
  const frame = changetype<usize>(tank) + (<usize>tankAt << 5); // 8 floats of 4 bytes
  v128.store(frame, f32x4.add(a, f32x4.splat(inL - share)));
  v128.store(frame, f32x4.add(b, f32x4.splat(inR - share)), 16);
  tankAt = (tankAt + 1) & (TANK_SIZE - 1);
  tankL = tankSigned(a);
  tankR = tankSigned(b);
}
```
