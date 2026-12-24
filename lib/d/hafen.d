/**
 * Klanghafen's building blocks in D (betterC). The same blocks with the same numbers as
 * lib/c/hafen_lib.h; docs/library.md lists them.
 *
 *   import hafen;
 *   __gshared Osc osc;                        // blocks are globals: nothing allocates
 *   osc.initialize(sampleRate);               // in hafen_prepare
 *   const x = osc.saw().through(filter).through(reverb);
 *
 * The reverbs, chorus, pitch shifter and instruments are ports of the Synthesis ToolKit (STK)
 * by Perry R. Cook and Gary P. Scavone: lib/LICENSE-STK.txt.
 */
module hafen;

import core.stdc.math : atan2f, cosf, expf, fabsf, floorf, fmaxf, fminf, log10f, powf, sinf, sqrtf, tanf, tanhf;

nothrow @nogc:

private enum float tau = 6.28318530718f, pi = 3.14159265359f;

private float clamp(float x, float low, float high) { return x < low ? low : x > high ? high : x; }
float db(float value) { return powf(10, value / 20); }
float noteHz(float key) { return 440 * powf(2, (key - 69) / 12); }

/// Sends a sample through an effect: x.through(filter).through(reverb)
float through(E)(float x, ref E effect) { return effect.tick(x); }

/// White noise, -1..1, the same series every time.
struct Noise
{
    uint state;
    nothrow @nogc:
    void initialize() { state = 22222; }
    float tick()
    {
        state = state * 1664525u + 1013904223u;
        return cast(float) cast(int) state / 2147483648.0f;
    }
}

private float blep(float t, float step)
{
    if (t < step)
    {
        t /= step;
        return t + t - t * t - 1;
    }
    if (t > 1 - step)
    {
        t = (t - 1) / step;
        return t * t + t + t + 1;
    }
    return 0;
}

/// Sine, and saw and square without aliasing (polyBLEP).
struct Osc
{
    float rate = 0, phase = 0, step = 0;
    nothrow @nogc:
    void freq(float hz) { step = hz / rate; }
    void clear() { phase = 0; }
    void initialize(float sampleRate)
    {
        rate = sampleRate;
        freq(440);
        clear();
    }
    private void advance()
    {
        phase += step;
        phase -= floorf(phase);
    }
    float sine()
    {
        const y = sinf(tau * phase);
        advance();
        return y;
    }
    float saw()
    {
        const y = 2 * phase - 1 - blep(phase, step);
        advance();
        return y;
    }
    float square()
    {
        float half = phase + 0.5f;
        half -= floorf(half);
        const y = (phase < 0.5f ? 1.0f : -1.0f) + blep(phase, step) - blep(half, step);
        advance();
        return y;
    }
    float triangle()
    {
        const y = 1 - 4 * fabsf(phase - 0.5f);
        advance();
        return y;
    }
}

/// Envelope. Times in seconds, sustain 0..1.
struct Adsr
{
    float rate = 0, attack = 0, decay = 0, sustain = 0, release = 0, value = 0, fall = 0;
    int stage; // 0 idle, 1 attack, 2 decay, 3 sustain, 4 release
    nothrow @nogc:
    void set(float a, float d, float s, float r)
    {
        attack = a;
        decay = d;
        sustain = s;
        release = r;
    }
    void clear() { value = 0; stage = 0; }
    void initialize(float sampleRate)
    {
        rate = sampleRate;
        set(0.005f, 0.1f, 0.7f, 0.2f);
        clear();
    }
    void on() { stage = 1; }
    void off()
    {
        if (stage != 0)
        {
            stage = 4;
            fall = value / fmaxf(1, release * rate);
        }
    }
    bool active() const { return stage != 0; }
    float tick()
    {
        if (stage == 1)
        {
            value += 1 / fmaxf(1, attack * rate);
            if (value >= 1) { value = 1; stage = 2; }
        }
        else if (stage == 2)
        {
            value -= (1 - sustain) / fmaxf(1, decay * rate);
            if (value <= sustain) { value = sustain; stage = 3; }
        }
        else if (stage == 3)
            value = sustain;
        else if (stage == 4)
        {
            value -= fall;
            if (value <= 0) { value = 0; stage = 0; }
        }
        return value;
    }
}

/// One pole lowpass; x - lowpass is a highpass.
struct OnePole
{
    float rate = 0, a = 0, y = 0;
    nothrow @nogc:
    void set(float hz) { a = expf(-tau * hz / rate); }
    void clear() { y = 0; }
    void initialize(float sampleRate)
    {
        rate = sampleRate;
        set(1000);
        clear();
    }
    float tick(float x)
    {
        y = (1 - a) * x + a * y;
        return y;
    }
}

struct DcBlock
{
    float x1 = 0, y1 = 0;
    nothrow @nogc:
    void clear() { x1 = 0; y1 = 0; }
    void initialize() { clear(); }
    float tick(float x)
    {
        y1 = x - x1 + 0.995f * y1;
        x1 = x;
        return y1;
    }
}

enum Kind { lowpass, highpass, bandpass, notch, peak, lowshelf, highshelf }

/// Biquad, with the formulas of Robert Bristow-Johnson's audio EQ cookbook.
struct Biquad
{
    float rate = 0, b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    nothrow @nogc:
    /// q: resonance (0.707 is flat); gainDb: boost or cut of peak and the shelves.
    void set(Kind kind, float hz, float q = 0.707f, float gainDb = 0)
    {
        const w = tau * clamp(hz, 10, rate * 0.49f) / rate;
        const cw = cosf(w), sw = sinf(w), alpha = sw / (2 * q);
        const a = powf(10, gainDb / 40), s = 2 * sqrtf(a) * alpha;
        float n0, n1, n2, m0 = 1 + alpha, m1 = -2 * cw, m2 = 1 - alpha;
        final switch (kind)
        {
        case Kind.lowpass: n0 = (1 - cw) / 2; n1 = 1 - cw; n2 = n0; break;
        case Kind.highpass: n0 = (1 + cw) / 2; n1 = -(1 + cw); n2 = n0; break;
        case Kind.bandpass: n0 = alpha; n1 = 0; n2 = -alpha; break;
        case Kind.notch: n0 = 1; n1 = -2 * cw; n2 = 1; break;
        case Kind.peak:
            n0 = 1 + alpha * a; n1 = -2 * cw; n2 = 1 - alpha * a;
            m0 = 1 + alpha / a; m2 = 1 - alpha / a;
            break;
        case Kind.lowshelf:
            n0 = a * ((a + 1) - (a - 1) * cw + s);
            n1 = 2 * a * ((a - 1) - (a + 1) * cw);
            n2 = a * ((a + 1) - (a - 1) * cw - s);
            m0 = (a + 1) + (a - 1) * cw + s;
            m1 = -2 * ((a - 1) + (a + 1) * cw);
            m2 = (a + 1) + (a - 1) * cw - s;
            break;
        case Kind.highshelf:
            n0 = a * ((a + 1) + (a - 1) * cw + s);
            n1 = -2 * a * ((a - 1) + (a + 1) * cw);
            n2 = a * ((a + 1) + (a - 1) * cw - s);
            m0 = (a + 1) - (a - 1) * cw + s;
            m1 = 2 * ((a - 1) - (a + 1) * cw);
            m2 = (a + 1) - (a - 1) * cw - s;
            break;
        }
        b0 = n0 / m0;
        b1 = n1 / m0;
        b2 = n2 / m0;
        a1 = m1 / m0;
        a2 = m2 / m0;
    }
    void clear() { x1 = 0; x2 = 0; y1 = 0; y2 = 0; }
    void initialize(float sampleRate)
    {
        rate = sampleRate;
        set(Kind.lowpass, 1000);
        clear();
    }
    float tick(float x)
    {
        const y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        return y;
    }
}

/// State variable filter (Andrew Simper): safe to sweep fast. tick returns the lowpass.
struct Svf
{
    float rate = 0, k = 0, a1 = 0, a2 = 0, a3 = 0, ic1 = 0, ic2 = 0, low = 0, band = 0, high = 0;
    nothrow @nogc:
    void set(float hz, float q = 0.707f)
    {
        const g = tanf(pi * clamp(hz, 10, rate * 0.49f) / rate);
        k = 1 / q;
        a1 = 1 / (1 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    void clear() { ic1 = 0; ic2 = 0; low = 0; band = 0; high = 0; }
    void initialize(float sampleRate)
    {
        rate = sampleRate;
        set(1000);
        clear();
    }
    float tick(float x)
    {
        const v3 = x - ic2;
        const v1 = a1 * ic1 + a2 * v3;
        const v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2 * v1 - ic1;
        ic2 = 2 * v2 - ic2;
        low = v2;
        band = v1;
        high = x - k * v1 - v2;
        return v2;
    }
}

/// Moog style ladder, 24 dB an octave (Stilson and Smith). Resonance 0..1 (near 1 it sings by
/// itself), drive 1 and up pushes the input into tanh.
struct Ladder
{
    float rate = 0, p = 0, k = 0, r = 0, drive = 0, scale = 0, prev = 0, oldx = 0;
    float[4] y = 0;
    float[3] old = 0;
    nothrow @nogc:
    void set(float hz, float resonance, float driveBy = 1)
    {
        const twice = rate * 2; // it runs at twice the rate
        const w = 2 * clamp(hz, 20, twice * 0.45f) / twice;
        p = w * (1.8f - 0.8f * w);
        k = 2 * p - 1;
        const t = (1 - p) * 1.386249f, t2 = 12 + t * t;
        r = resonance * (t2 + 6 * t) / (t2 - 6 * t);
        drive = driveBy < 0.001f ? 0.001f : driveBy;
        scale = 1 / tanhf(drive);
    }
    void clear() { prev = 0; oldx = 0; y[] = 0; old[] = 0; }
    void initialize(float sampleRate)
    {
        rate = sampleRate;
        set(1000, 0.3f);
        clear();
    }
    float tick(float x)
    {
        const driven = tanhf(drive * x) * scale;
        float sum = 0;
        foreach (half; 1 .. 3)
        {
            const input = prev + (driven - prev) * 0.5f * half - r * y[3];
            y[0] = input * p + oldx * p - k * y[0];
            foreach (i; 1 .. 4)
                y[i] = y[i - 1] * p + old[i - 1] * p - k * y[i];
            y[3] -= y[3] * y[3] * y[3] / 6;
            oldx = input;
            old[] = y[0 .. 3];
            sum += y[3];
        }
        prev = driven;
        if (!(fabsf(sum) < 1000))
        {
            clear(); // it ran away
            return 0;
        }
        return sum * 0.5f;
    }
}

/// A delay line of N samples.
struct Delay(int N)
{
    float[N] data = 0; // D's floats start as NaN
    int at;
    nothrow @nogc:
    void clear() { data[] = 0; at = 0; }
    void initialize() { clear(); }
    void write(float x)
    {
        data[at] = x;
        at = at + 1 == N ? 0 : at + 1;
    }
    /// The sample written `back` writes before the last one; 0 is the last.
    float tap(int back) const
    {
        int i = at - 1 - back;
        if (i < 0)
            i += N;
        return data[i];
    }
    /// The same between two samples.
    float read(float back) const
    {
        const i = cast(int) back;
        const frac = back - i;
        return tap(i) * (1 - frac) + tap(i + 1) * frac;
    }
}

private enum echoSize = 262144;

/// Echo, up to 5 seconds at 48 kHz. Time in seconds, feedback and mix 0..1.
struct Echo
{
    float rate = 0, time = 0, feedback = 0, mix = 0;
    Delay!echoSize line;
    nothrow @nogc:
    void set(float seconds, float back, float amount)
    {
        time = clamp(seconds * rate, 1, echoSize - 2);
        feedback = back;
        mix = amount;
    }
    void clear() { line.clear(); }
    void initialize(float sampleRate)
    {
        rate = sampleRate;
        clear();
        set(0.3f, 0.35f, 0.3f);
    }
    float tick(float x)
    {
        const wet = line.read(time - 1);
        line.write(x + wet * feedback);
        return x + (wet - x) * mix;
    }
}

private enum chorusSize = 16384;

/// Chorus (STK). Delay in milliseconds (up to 50), sweep speed in Hz, depth and mix 0..1.
struct Chorus
{
    float rate = 0, base = 0, depth = 0, mix = 0, right = 0;
    Osc[2] lfo;
    Delay!chorusSize[2] line;
    nothrow @nogc:
    void set(float delayMs, float speed, float amount, float wet)
    {
        base = clamp(delayMs * 0.001f * rate, 2, chorusSize / 2);
        lfo[0].freq(speed);
        lfo[1].freq(speed * 1.1111f);
        depth = amount;
        mix = wet;
    }
    void clear()
    {
        foreach (i; 0 .. 2)
        {
            line[i].clear();
            lfo[i].clear();
        }
        right = 0;
    }
    void initialize(float sampleRate)
    {
        rate = sampleRate;
        foreach (i; 0 .. 2)
        {
            lfo[i].initialize(sampleRate);
            line[i].clear();
        }
        set(20, 0.2f, 0.05f, 0.5f);
        right = 0;
    }
    float tick(float x)
    {
        const left = base * 0.707f * (1 + depth * lfo[0].sine());
        const other = base * 0.5f * (1 - depth * lfo[1].sine());
        line[0].write(x);
        line[1].write(x);
        right = mix * (line[1].read(other) - x) + x;
        return mix * (line[0].read(left) - x) + x;
    }
}

private enum pitchLength = 5024;

/// Pitch shifter (STK): ratio 2 is an octave up, 0.5 an octave down.
struct PitchShift
{
    float step = 0, delay = 0, mix = 0;
    Delay!8192 line;
    nothrow @nogc:
    void set(float ratio, float wet)
    {
        step = 1 - ratio;
        if (ratio == 1)
            delay = pitchLength / 2 + 12;
        mix = wet;
    }
    void clear() { line.clear(); }
    void initialize(float sampleRate)
    {
        delay = 0;
        clear();
        set(1, 0.5f);
    }
    float tick(float x)
    {
        const float length = pitchLength, half = pitchLength / 2;
        delay += step;
        while (delay >= length)
            delay -= length;
        while (delay < 0)
            delay += length;
        float other = delay + half;
        if (other >= length)
            other -= length;
        const fade = 0.5f * (cosf(cast(float) cast(int) delay * (tau / length)) + 1);
        const fadeOther = 0.5f * (cosf(cast(float) cast(int) other * (tau / length)) + 1);
        const early = line.tap(cast(int) other);
        line.write(x);
        const wet = fade * early + fadeOther * line.read(delay);
        return mix * wet + (1 - mix) * x;
    }
}

/// Soft clipping: amount 0 changes nothing, 1 is heavy.
float drive(float x, float amount)
{
    const gain = 1 + amount * amount * 30;
    return gain * x / (1 + (gain - 1) * fabsf(x));
}

/// The same as an effect, for through.
struct Drive
{
    float amount = 0;
    nothrow @nogc:
    float tick(float x) const { return .drive(x, amount); }
}

/// Threshold in dB, ratio like 4 (to 1), attack and release in seconds. gain is what it applies.
struct Compressor
{
    float rate = 0, threshold = 0, ratio = 0, attack = 0, release = 0, level = 0, gain = 0;
    nothrow @nogc:
    void set(float over, float to, float a, float r)
    {
        threshold = over;
        ratio = to;
        attack = expf(-1 / fmaxf(1, a * rate));
        release = expf(-1 / fmaxf(1, r * rate));
    }
    void clear() { level = 0; gain = 1; }
    void initialize(float sampleRate)
    {
        rate = sampleRate;
        set(-18, 4, 0.005f, 0.1f);
        clear();
    }
    /// sidechain: what it listens to, the signal itself or another one.
    float key(float x, float sidechain)
    {
        const input = fabsf(sidechain);
        const keep = input > level ? attack : release;
        level = keep * level + (1 - keep) * input;
        const over = 20 * log10f(level + 1e-9f) - threshold;
        gain = over > 0 ? db(over * (1 / ratio - 1)) : 1;
        return x * gain;
    }
    float tick(float x) { return key(x, x); }
}

private bool isPrime(int n)
{
    if (n % 2 == 0)
        return n == 2;
    for (int i = 3; i * i <= n; i += 2)
        if (n % i == 0)
            return false;
    return true;
}
// A line length for this sample rate: STK takes the next odd prime.
private int primeLength(int length, float scale, int most)
{
    int n = cast(int) floorf(scale * length);
    if (n % 2 == 0)
        ++n;
    while (!isPrime(n))
        n += 2;
    return n < most ? n : most;
}
// One allpass of the Schroeder reverbs.
private float allpass(int N)(ref Delay!N line, int length, float x)
{
    const delayed = line.tap(length);
    const fed = 0.7f * delayed + x;
    line.write(fed);
    return -(0.7f * fed) + delayed;
}
private float combGain(int length, float t60, float rate) { return powf(10, -3.0f * length / (t60 * rate)); }

/// PRCRev (Perry R. Cook): the cheapest reverb. t60: seconds until the tail is 60 dB down.
struct PrcRev
{
    float rate = 0, mix = 0, right = 0;
    int[4] length;
    float[2] comb = 0;
    Delay!4096[2] allpasses;
    Delay!10240[2] combs;
    nothrow @nogc:
    void set(float t60, float wet)
    {
        foreach (i; 0 .. 2)
            comb[i] = combGain(length[i + 2], t60, rate);
        mix = wet;
    }
    void clear()
    {
        foreach (i; 0 .. 2)
        {
            allpasses[i].clear();
            combs[i].clear();
        }
        right = 0;
    }
    void initialize(float sampleRate)
    {
        static immutable int[4] lengths = [341, 613, 1557, 2137];
        rate = sampleRate;
        foreach (i; 0 .. 4)
        {
            const most = i < 2 ? 4094 : 10238;
            length[i] = rate == 44_100 ? lengths[i] : primeLength(lengths[i], rate / 44_100.0f, most);
        }
        clear();
        set(1, 0.3f);
    }
    float tick(float x)
    {
        const a = allpass(allpasses[0], length[0], x);
        const b = allpass(allpasses[1], length[1], a);
        float[2] sides = 0;
        foreach (i; 0 .. 2)
        {
            const n = length[i + 2];
            combs[i].write(b + comb[i] * combs[i].tap(n));
            sides[i] = mix * combs[i].tap(n) + (1 - mix) * x;
        }
        right = sides[1];
        return sides[0];
    }
}

/// JCRev (John Chowning): three allpasses, four damped combs.
struct JcRev
{
    float rate = 0, mix = 0, right = 0;
    int[9] length;
    float[4] comb = 0, damp = 0;
    Delay!8192[4] combs;
    Delay!2048[3] allpasses;
    Delay!1024[2] outs;
    nothrow @nogc:
    void set(float t60, float wet)
    {
        foreach (i; 0 .. 4)
            comb[i] = combGain(length[i], t60, rate);
        mix = wet;
    }
    void clear()
    {
        foreach (ref d; combs) d.clear();
        foreach (ref d; allpasses) d.clear();
        foreach (ref d; outs) d.clear();
        damp[] = 0;
        right = 0;
    }
    void initialize(float sampleRate)
    {
        static immutable int[9] lengths = [1116, 1356, 1422, 1617, 225, 341, 441, 211, 179];
        rate = sampleRate;
        foreach (i; 0 .. 9)
        {
            const size = i < 4 ? 8192 : i < 7 ? 2048 : 1024;
            length[i] = rate == 44_100 ? lengths[i] : primeLength(lengths[i], rate / 44_100.0f, size - 2);
        }
        clear();
        set(1, 0.3f);
    }
    float tick(float x)
    {
        float a = x;
        foreach (i; 0 .. 3)
            a = allpass(allpasses[i], length[i + 4], a);
        float sum = 0;
        foreach (i; 0 .. 4)
        {
            // The damping: a one pole lowpass with its pole at 0.2.
            damp[i] = 0.8f * (comb[i] * combs[i].tap(length[i])) + 0.2f * damp[i];
            const fed = a + damp[i];
            combs[i].write(fed);
            sum += fed;
        }
        outs[0].write(sum);
        outs[1].write(sum);
        const dry = (1 - mix) * x;
        right = 0.7f * (mix * outs[1].tap(length[8]) + dry);
        return 0.7f * (mix * outs[0].tap(length[7]) + dry);
    }
}

/// NRev: six combs, then allpasses. Denser than the two above.
struct NRev
{
    float rate = 0, mix = 0, right = 0, lowpassed = 0;
    int[14] length;
    float[6] comb = 0;
    Delay!18432[6] combs;
    Delay!4096[8] allpasses;
    nothrow @nogc:
    void set(float t60, float wet)
    {
        foreach (i; 0 .. 6)
            comb[i] = combGain(length[i], t60, rate);
        mix = wet;
    }
    void clear()
    {
        foreach (ref d; combs) d.clear();
        foreach (ref d; allpasses) d.clear();
        lowpassed = 0;
        right = 0;
    }
    void initialize(float sampleRate)
    {
        static immutable int[14] lengths = [1433, 1601, 1867, 2053, 2251, 2399, 347, 113, 37, 59, 53, 43, 37, 29];
        rate = sampleRate;
        foreach (i; 0 .. 14)
        {
            const size = i < 6 ? 18432 : 4096;
            length[i] = primeLength(lengths[i], rate / 25_641.0f, size - 2);
        }
        clear();
        set(1, 0.3f);
    }
    float tick(float x)
    {
        float sum = 0;
        foreach (i; 0 .. 6)
        {
            combs[i].write(x + comb[i] * combs[i].tap(length[i]));
            sum += combs[i].tap(length[i]);
        }
        foreach (i; 0 .. 3)
            sum = allpass(allpasses[i], length[i + 6], sum);
        lowpassed = 0.7f * lowpassed + 0.3f * sum;
        const a = allpass(allpasses[3], length[9], lowpassed);
        const left = allpass(allpasses[4], length[10], a);
        const other = allpass(allpasses[5], length[11], a);
        const dry = (1 - mix) * x;
        right = mix * other + dry;
        return mix * left + dry;
    }
}

/// Freeverb (Jezar at Dreampoint, public domain), as in STK. room, damp and mix 0..1.
struct Freeverb
{
    float room = 0, damp = 0, dry = 0, wet = 0, right = 0;
    int[24] length;
    float[16] low = 0;
    Delay!8192[16] combs;
    Delay!4096[8] allpasses;
    nothrow @nogc:
    void set(float size, float damping, float mix)
    {
        float w = 3 * mix, d = 2 * (1 - mix);
        w /= w + d;
        d /= w + d;
        wet = w;
        dry = d;
        room = size * 0.28f + 0.7f;
        damp = damping * 0.4f;
    }
    void clear()
    {
        foreach (ref d; combs) d.clear();
        foreach (ref d; allpasses) d.clear();
        low[] = 0;
        right = 0;
    }
    void initialize(float sampleRate)
    {
        static immutable int[8] combLengths = [1617, 1557, 1491, 1422, 1356, 1277, 1188, 1116];
        static immutable int[4] allpassLengths = [225, 556, 441, 341];
        const scale = sampleRate / 44_100.0f;
        foreach (i; 0 .. 24)
        {
            const isComb = i < 16;
            const size = isComb ? 8192 : 4096;
            const base = isComb ? combLengths[i % 8] : allpassLengths[i % 4];
            const spread = (isComb && i >= 8) || i >= 20 ? 23 : 0;
            const n = cast(int) floorf(scale * base) + spread;
            length[i] = n < size - 2 ? n : size - 2;
        }
        clear();
        set(0.75f, 0.25f, 0.3f);
    }
    float tick(float x)
    {
        const input = (x + x) * 0.015f;
        float[2] sides = 0;
        foreach (i; 0 .. 16)
        {
            low[i] = (1 - damp) * combs[i].tap(length[i] - 1) + damp * low[i];
            const fed = input + room * low[i];
            combs[i].write(fed);
            sides[i / 8] += fed;
        }
        foreach (i; 0 .. 8)
        {
            const delayed = allpasses[i].tap(length[i + 16] - 1);
            const fed = sides[i / 4] + 0.5f * delayed;
            allpasses[i].write(fed);
            sides[i / 4] = -fed + 1.5f * delayed;
        }
        right = sides[1] * wet + x * dry;
        return sides[0] * wet + x * dry;
    }
}

private enum pluckSize = 8192;

/// Plucked string (Karplus-Strong, STK), down to 40 Hz.
struct Pluck
{
    float rate = 0, gain = 0, coeff = 0, apOut = 0, zero = 0;
    int lag;
    Noise noise;
    Delay!pluckSize line;
    nothrow @nogc:
    void clear()
    {
        line.clear();
        apOut = 0;
        zero = 0;
    }
    void initialize(float sampleRate)
    {
        rate = sampleRate;
        gain = 0;
        coeff = 0;
        lag = 1;
        noise.initialize();
        clear();
    }
    // An allpass interpolated delay of lag samples plus a fraction.
    private float vibrate(float x)
    {
        line.write(x);
        apOut = coeff * (line.tap(lag) - apOut) + line.tap(lag + 1);
        return apOut;
    }
    void noteOn(float hz, float velocity)
    {
        // The loop is the line, the filter (half a sample) and one sample of feedback.
        const length = clamp(rate / hz - 1.5f, 1.5f, pluckSize - 4);
        lag = cast(int) (length - 0.5f);
        const frac = length - lag;
        coeff = (1 - frac) / (1 + frac);
        gain = 0.995f + hz * 0.000005f;
        if (gain >= 1)
            gain = 0.99999f;
        const pole = 0.999f - velocity * 0.15f;
        float pick = 0;
        for (int i = 0; i < length; ++i) // one period of filtered noise
        {
            pick = (1 - pole) * (velocity * 0.5f * noise.tick()) + pole * pick;
            vibrate(0.6f * apOut + pick);
        }
    }
    void noteOff() { gain = 0.5f; }
    float tick()
    {
        const input = apOut * gain;
        const filtered = 0.5f * input + 0.5f * zero;
        zero = input;
        return 3 * vibrate(filtered);
    }
}

private enum clarinetSize = 4096;

/// Clarinet (STK): a reed and a tube.
struct Clarinet
{
    float rate = 0, length = 0, value = 0, target = 0, speed = 0, outGain = 0, zero = 0, last = 0;
    Noise noise;
    Osc vibrato;
    Delay!clarinetSize bore;
    nothrow @nogc:
    void clear()
    {
        bore.clear();
        vibrato.clear();
        value = 0;
        target = 0;
        zero = 0;
        last = 0;
    }
    void initialize(float sampleRate)
    {
        rate = sampleRate;
        length = 100;
        speed = 0.001f;
        outGain = 1;
        noise.initialize();
        vibrato.initialize(sampleRate);
        vibrato.freq(5.735f);
        clear();
    }
    void noteOn(float hz, float velocity)
    {
        length = clamp(rate / hz * 0.5f - 0.5f - 1, 1, clarinetSize - 3);
        target = 0.55f + velocity * 0.3f;
        speed = velocity * 0.005f;
        outGain = velocity + 0.001f;
    }
    void noteOff()
    {
        target = 0;
        speed = 0.005f;
    }
    float tick()
    {
        value = value < target ? fminf(value + speed, target) : fmaxf(value - speed, target);
        float breath = value;
        breath += breath * 0.2f * noise.tick();
        breath += breath * 0.1f * vibrato.sine();
        const back = 0.5f * last + 0.5f * zero;
        zero = last;
        const difference = -0.95f * back - breath;
        const reed = clamp(0.7f - 0.3f * difference, -1, 1);
        bore.write(breath + difference * reed);
        last = bore.read(length);
        return last * outGain;
    }
}

private enum fluteSize = 8192;

/// Flute (STK): a jet of air and a tube, down to 40 Hz. It plays a little sharp.
struct Flute
{
    float rate = 0, boreLength = 0, jetLength = 0, pole = 0, lowpassed = 0, dcIn = 0, dcOut = 0, last = 0;
    float value = 0, target = 0, attack = 0, decayStep = 0, release = 0, pressure = 0, outGain = 0;
    int stage;
    Noise noise;
    Osc vibrato;
    Delay!fluteSize bore, jet;
    nothrow @nogc:
    void clear()
    {
        bore.clear();
        jet.clear();
        vibrato.clear();
        lowpassed = 0;
        dcIn = 0;
        dcOut = 0;
        last = 0;
        value = 0;
        target = 0;
        stage = 0;
    }
    void initialize(float sampleRate)
    {
        rate = sampleRate;
        boreLength = 100;
        jetLength = 32;
        pole = 0.7f - 0.1f * 22_050.0f / sampleRate;
        attack = 0.001f;
        decayStep = 0.2f / (0.01f * sampleRate);
        release = 0.001f;
        pressure = 0;
        outGain = 1;
        noise.initialize();
        vibrato.initialize(sampleRate);
        vibrato.freq(5.925f);
        clear();
    }
    void noteOn(float hz, float velocity)
    {
        const tube = hz * 0.66666f;
        const w = tau * tube / rate;
        const phaseDelay = atan2f(pole * sinf(w), 1 - pole * cosf(w)) / w;
        boreLength = clamp(rate / tube - phaseDelay - 1, 1, fluteSize - 3);
        jetLength = boreLength * 0.32f;
        pressure = (1.1f + velocity * 0.2f) / 0.8f;
        attack = velocity * 0.02f;
        outGain = velocity + 0.001f;
        target = 1;
        stage = 1;
    }
    void noteOff()
    {
        release = 0.01f;
        target = 0;
        stage = 4;
    }
    float tick()
    {
        if (stage == 1)
        {
            value += attack;
            if (value >= target) { value = target; target = 0.8f; stage = 2; }
        }
        else if (stage == 2)
            value = fmaxf(value - decayStep, target);
        else if (stage == 4)
        {
            value -= release;
            if (value <= 0) { value = 0; stage = 0; }
        }
        float breath = pressure * value;
        const hiss = 0.15f * noise.tick();
        breath += breath * (hiss + 0.05f * vibrato.sine());
        lowpassed = (1 - pole) * last + pole * lowpassed;
        const reflected = -lowpassed;
        jet.write(breath - 0.5f * reflected);
        const blown = jet.read(jetLength);
        const table = clamp(blown * (blown * blown - 1), -1, 1);
        dcOut = table - dcIn + 0.99f * dcOut;
        dcIn = table;
        bore.write(dcOut + 0.5f * reflected);
        last = bore.read(boreLength);
        return 0.3f * last * outGain;
    }
}
