/*
 * Klanghafen's building blocks, in C (and C++, see lib/cpp/hafen_lib.hpp). The other languages
 * have the same blocks with the same numbers; docs/library.md lists them.
 *
 *   static hf_osc osc;                      keep blocks as globals: some are large, none allocate
 *   hf_osc_init(&osc, sample_rate);         in hafen_prepare (and again never copy the block)
 *   hf_osc_freq(&osc, 220);
 *   float x = hf_osc_saw(&osc);             one sample per call
 *
 * A block is all zero until its _init. _clear silences it and keeps its settings.
 * Effects take and return one sample, so they chain: hf_echo_tick(&echo, hf_svf_tick(&filter, x)).
 * Stereo effects return the left sample and keep the right one in .right.
 *
 * The reverbs, chorus, pitch shifter, plucked string, clarinet and flute are ports of the
 * Synthesis ToolKit (STK) by Perry R. Cook and Gary P. Scavone, Stanford CCRMA and McGill:
 * lib/LICENSE-STK.txt.
 */
#ifndef HAFEN_LIB_H
#define HAFEN_LIB_H

#include <math.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HF_TAU 6.28318530718f

static inline float hf_clamp(float x, float low, float high) { return x < low ? low : x > high ? high : x; }
static inline float hf_db(float db) { return powf(10.0f, db / 20.0f); } /* decibels to a factor */
static inline float hf_note_hz(float key) { return 440.0f * powf(2.0f, (key - 69.0f) / 12.0f); }

/* ---- noise: white, -1..1, the same series every time ------------------------------------- */

typedef struct { uint32_t state; } hf_noise;

static inline void hf_noise_init(hf_noise* n) { n->state = 22222u; }
static inline float hf_noise_tick(hf_noise* n)
{
    n->state = n->state * 1664525u + 1013904223u;
    return (float) (int32_t) n->state / 2147483648.0f;
}

/* ---- oscillator: sine, and saw and square without aliasing (polyBLEP) -------------------- */

typedef struct { float rate, phase, step; } hf_osc;

static inline void hf_osc_freq(hf_osc* o, float hz) { o->step = hz / o->rate; }
static inline void hf_osc_clear(hf_osc* o) { o->phase = 0; }
static inline void hf_osc_init(hf_osc* o, float rate)
{
    o->rate = rate;
    hf_osc_freq(o, 440.0f);
    hf_osc_clear(o);
}

static inline void hf_osc_advance(hf_osc* o)
{
    o->phase += o->step;
    o->phase -= floorf(o->phase);
}
static inline float hf_blep(float t, float step) /* smooths the step of a saw or square */
{
    if (t < step) {
        t /= step;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - step) {
        t = (t - 1.0f) / step;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}
static inline float hf_osc_sine(hf_osc* o)
{
    const float y = sinf(HF_TAU * o->phase);
    hf_osc_advance(o);
    return y;
}
static inline float hf_osc_saw(hf_osc* o)
{
    const float y = 2.0f * o->phase - 1.0f - hf_blep(o->phase, o->step);
    hf_osc_advance(o);
    return y;
}
static inline float hf_osc_square(hf_osc* o)
{
    float half = o->phase + 0.5f;
    half -= floorf(half);
    const float y = (o->phase < 0.5f ? 1.0f : -1.0f) + hf_blep(o->phase, o->step) - hf_blep(half, o->step);
    hf_osc_advance(o);
    return y;
}
static inline float hf_osc_triangle(hf_osc* o)
{
    const float y = 1.0f - 4.0f * fabsf(o->phase - 0.5f);
    hf_osc_advance(o);
    return y;
}

/* ---- envelope: attack, decay, sustain, release ------------------------------------------- */

typedef struct {
    float rate, attack, decay, sustain, release, value, fall;
    int stage; /* 0 idle, 1 attack, 2 decay, 3 sustain, 4 release */
} hf_adsr;

/* Times in seconds, sustain 0..1. */
static inline void hf_adsr_set(hf_adsr* e, float attack, float decay, float sustain, float release)
{
    e->attack = attack;
    e->decay = decay;
    e->sustain = sustain;
    e->release = release;
}
static inline void hf_adsr_clear(hf_adsr* e)
{
    e->value = 0;
    e->stage = 0;
}
static inline void hf_adsr_init(hf_adsr* e, float rate)
{
    e->rate = rate;
    hf_adsr_set(e, 0.005f, 0.1f, 0.7f, 0.2f);
    hf_adsr_clear(e);
}
static inline void hf_adsr_on(hf_adsr* e) { e->stage = 1; }
static inline void hf_adsr_off(hf_adsr* e)
{
    if (e->stage != 0) {
        e->stage = 4;
        e->fall = e->value / fmaxf(1.0f, e->release * e->rate);
    }
}
static inline int hf_adsr_active(const hf_adsr* e) { return e->stage != 0; }
static inline float hf_adsr_tick(hf_adsr* e)
{
    if (e->stage == 1) {
        e->value += 1.0f / fmaxf(1.0f, e->attack * e->rate);
        if (e->value >= 1.0f) {
            e->value = 1.0f;
            e->stage = 2;
        }
    } else if (e->stage == 2) {
        e->value -= (1.0f - e->sustain) / fmaxf(1.0f, e->decay * e->rate);
        if (e->value <= e->sustain) {
            e->value = e->sustain;
            e->stage = 3;
        }
    } else if (e->stage == 3) {
        e->value = e->sustain;
    } else if (e->stage == 4) {
        e->value -= e->fall;
        if (e->value <= 0.0f) {
            e->value = 0.0f;
            e->stage = 0;
        }
    }
    return e->value;
}

/* ---- one pole lowpass (x - lowpass is a highpass) and DC blocker ------------------------- */

typedef struct { float rate, a, y; } hf_onepole;

static inline void hf_onepole_set(hf_onepole* f, float hz) { f->a = expf(-HF_TAU * hz / f->rate); }
static inline void hf_onepole_clear(hf_onepole* f) { f->y = 0; }
static inline void hf_onepole_init(hf_onepole* f, float rate)
{
    f->rate = rate;
    hf_onepole_set(f, 1000.0f);
    hf_onepole_clear(f);
}
static inline float hf_onepole_tick(hf_onepole* f, float x)
{
    f->y = (1.0f - f->a) * x + f->a * f->y;
    return f->y;
}

typedef struct { float x1, y1; } hf_dcblock;

static inline void hf_dcblock_clear(hf_dcblock* f) { f->x1 = f->y1 = 0; }
static inline void hf_dcblock_init(hf_dcblock* f) { hf_dcblock_clear(f); }
static inline float hf_dcblock_tick(hf_dcblock* f, float x)
{
    f->y1 = x - f->x1 + 0.995f * f->y1;
    f->x1 = x;
    return f->y1;
}

/* ---- biquad: the formulas of Robert Bristow-Johnson's audio EQ cookbook ------------------ */

enum { HF_LOWPASS, HF_HIGHPASS, HF_BANDPASS, HF_NOTCH, HF_PEAK, HF_LOWSHELF, HF_HIGHSHELF };

typedef struct { float rate, b0, b1, b2, a1, a2, x1, x2, y1, y2; } hf_biquad;

/* q: resonance (0.707 is flat); db: boost or cut of HF_PEAK and the shelves. */
static inline void hf_biquad_set(hf_biquad* f, int kind, float hz, float q, float db)
{
    const float w = HF_TAU * hf_clamp(hz, 10.0f, f->rate * 0.49f) / f->rate;
    const float cw = cosf(w), sw = sinf(w), alpha = sw / (2.0f * q);
    const float a = powf(10.0f, db / 40.0f), s = 2.0f * sqrtf(a) * alpha;
    float b0, b1, b2, a0 = 1.0f + alpha, a1 = -2.0f * cw, a2 = 1.0f - alpha;
    switch (kind) {
    case HF_HIGHPASS: b0 = (1.0f + cw) / 2.0f; b1 = -(1.0f + cw); b2 = b0; break;
    case HF_BANDPASS: b0 = alpha; b1 = 0.0f; b2 = -alpha; break;
    case HF_NOTCH: b0 = 1.0f; b1 = -2.0f * cw; b2 = 1.0f; break;
    case HF_PEAK:
        b0 = 1.0f + alpha * a; b1 = -2.0f * cw; b2 = 1.0f - alpha * a;
        a0 = 1.0f + alpha / a; a2 = 1.0f - alpha / a;
        break;
    case HF_LOWSHELF:
        b0 = a * ((a + 1.0f) - (a - 1.0f) * cw + s);
        b1 = 2.0f * a * ((a - 1.0f) - (a + 1.0f) * cw);
        b2 = a * ((a + 1.0f) - (a - 1.0f) * cw - s);
        a0 = (a + 1.0f) + (a - 1.0f) * cw + s;
        a1 = -2.0f * ((a - 1.0f) + (a + 1.0f) * cw);
        a2 = (a + 1.0f) + (a - 1.0f) * cw - s;
        break;
    case HF_HIGHSHELF:
        b0 = a * ((a + 1.0f) + (a - 1.0f) * cw + s);
        b1 = -2.0f * a * ((a - 1.0f) + (a + 1.0f) * cw);
        b2 = a * ((a + 1.0f) + (a - 1.0f) * cw - s);
        a0 = (a + 1.0f) - (a - 1.0f) * cw + s;
        a1 = 2.0f * ((a - 1.0f) - (a + 1.0f) * cw);
        a2 = (a + 1.0f) - (a - 1.0f) * cw - s;
        break;
    default: b0 = (1.0f - cw) / 2.0f; b1 = 1.0f - cw; b2 = b0; break; /* HF_LOWPASS */
    }
    f->b0 = b0 / a0;
    f->b1 = b1 / a0;
    f->b2 = b2 / a0;
    f->a1 = a1 / a0;
    f->a2 = a2 / a0;
}
static inline void hf_biquad_clear(hf_biquad* f) { f->x1 = f->x2 = f->y1 = f->y2 = 0; }
static inline void hf_biquad_init(hf_biquad* f, float rate)
{
    f->rate = rate;
    hf_biquad_set(f, HF_LOWPASS, 1000.0f, 0.707f, 0.0f);
    hf_biquad_clear(f);
}
static inline float hf_biquad_tick(hf_biquad* f, float x)
{
    const float y = f->b0 * x + f->b1 * f->x1 + f->b2 * f->x2 - f->a1 * f->y1 - f->a2 * f->y2;
    f->x2 = f->x1;
    f->x1 = x;
    f->y2 = f->y1;
    f->y1 = y;
    return y;
}

/* ---- state variable filter (Andrew Simper): safe to sweep fast. Low, band and high ------- */

typedef struct { float rate, k, a1, a2, a3, ic1, ic2, low, band, high; } hf_svf;

static inline void hf_svf_set(hf_svf* f, float hz, float q)
{
    const float g = tanf(HF_TAU / 2.0f * hf_clamp(hz, 10.0f, f->rate * 0.49f) / f->rate);
    f->k = 1.0f / q;
    f->a1 = 1.0f / (1.0f + g * (g + f->k));
    f->a2 = g * f->a1;
    f->a3 = g * f->a2;
}
static inline void hf_svf_clear(hf_svf* f) { f->ic1 = f->ic2 = f->low = f->band = f->high = 0; }
static inline void hf_svf_init(hf_svf* f, float rate)
{
    f->rate = rate;
    hf_svf_set(f, 1000.0f, 0.707f);
    hf_svf_clear(f);
}
/* Returns the lowpass; .band and .high are the other two. */
static inline float hf_svf_tick(hf_svf* f, float x)
{
    const float v3 = x - f->ic2;
    const float v1 = f->a1 * f->ic1 + f->a2 * v3;
    const float v2 = f->ic2 + f->a2 * f->ic1 + f->a3 * v3;
    f->ic1 = 2.0f * v1 - f->ic1;
    f->ic2 = 2.0f * v2 - f->ic2;
    f->low = v2;
    f->band = v1;
    f->high = x - f->k * v1 - v2;
    return v2;
}

/* ---- ladder filter: the Moog shape, 24 dB an octave, with drive --------------------------- */

typedef struct { float rate, p, k, r, drive, scale, prev, oldx, y1, y2, y3, y4, old1, old2, old3; } hf_ladder;

/* resonance 0..1 (near 1 it sings by itself), drive 1 and up pushes the input into tanh. */
static inline void hf_ladder_set(hf_ladder* f, float hz, float resonance, float drive)
{
    const float twice = f->rate * 2.0f; /* it runs at twice the rate */
    const float w = 2.0f * hf_clamp(hz, 20.0f, twice * 0.45f) / twice;
    f->p = w * (1.8f - 0.8f * w);
    f->k = 2.0f * f->p - 1.0f;
    const float t = (1.0f - f->p) * 1.386249f, t2 = 12.0f + t * t;
    f->r = resonance * (t2 + 6.0f * t) / (t2 - 6.0f * t);
    f->drive = drive < 0.001f ? 0.001f : drive;
    f->scale = 1.0f / tanhf(f->drive);
}
static inline void hf_ladder_clear(hf_ladder* f)
{
    f->prev = f->oldx = f->y1 = f->y2 = f->y3 = f->y4 = f->old1 = f->old2 = f->old3 = 0;
}
static inline void hf_ladder_init(hf_ladder* f, float rate)
{
    f->rate = rate;
    hf_ladder_set(f, 1000.0f, 0.3f, 1.0f);
    hf_ladder_clear(f);
}
static inline float hf_ladder_tick(hf_ladder* f, float x)
{
    const float driven = tanhf(f->drive * x) * f->scale;
    float sum = 0;
    for (int half = 1; half <= 2; ++half) {
        const float in = f->prev + (driven - f->prev) * 0.5f * (float) half - f->r * f->y4;
        f->y1 = in * f->p + f->oldx * f->p - f->k * f->y1;
        f->y2 = f->y1 * f->p + f->old1 * f->p - f->k * f->y2;
        f->y3 = f->y2 * f->p + f->old2 * f->p - f->k * f->y3;
        f->y4 = f->y3 * f->p + f->old3 * f->p - f->k * f->y4;
        f->y4 -= f->y4 * f->y4 * f->y4 / 6.0f;
        f->oldx = in;
        f->old1 = f->y1;
        f->old2 = f->y2;
        f->old3 = f->y3;
        sum += f->y4;
    }
    f->prev = driven;
    if (!(fabsf(sum) < 1000.0f)) { /* it ran away */
        hf_ladder_clear(f);
        return 0;
    }
    return sum * 0.5f;
}

/* ---- delay line, on memory you give it --------------------------------------------------- */

typedef struct { float* data; int size, at; } hf_delay;

static inline void hf_delay_clear(hf_delay* d)
{
    memset(d->data, 0, sizeof(float) * (size_t) d->size);
    d->at = 0;
}
static inline void hf_delay_init(hf_delay* d, float* data, int size)
{
    d->data = data;
    d->size = size;
    hf_delay_clear(d);
}
static inline void hf_delay_write(hf_delay* d, float x)
{
    d->data[d->at] = x;
    d->at = d->at + 1 == d->size ? 0 : d->at + 1;
}
/* The sample written n writes before the last one; 0 is the last. n below size. */
static inline float hf_delay_tap(const hf_delay* d, int n)
{
    int i = d->at - 1 - n;
    if (i < 0)
        i += d->size;
    return d->data[i];
}
/* The same between two samples. */
static inline float hf_delay_read(const hf_delay* d, float n)
{
    const int i = (int) n;
    const float frac = n - (float) i;
    return hf_delay_tap(d, i) * (1.0f - frac) + hf_delay_tap(d, i + 1) * frac;
}

/* ---- echo: up to 5 seconds at 48 kHz ----------------------------------------------------- */

#define HF_ECHO_SIZE 262144

typedef struct {
    float rate, time, feedback, mix;
    hf_delay line;
    float data[HF_ECHO_SIZE];
} hf_echo;

/* Time in seconds, feedback and mix 0..1. */
static inline void hf_echo_set(hf_echo* e, float time, float feedback, float mix)
{
    e->time = hf_clamp(time * e->rate, 1.0f, (float) (HF_ECHO_SIZE - 2));
    e->feedback = feedback;
    e->mix = mix;
}
static inline void hf_echo_clear(hf_echo* e) { hf_delay_clear(&e->line); }
static inline void hf_echo_init(hf_echo* e, float rate)
{
    e->rate = rate;
    hf_delay_init(&e->line, e->data, HF_ECHO_SIZE);
    hf_echo_set(e, 0.3f, 0.35f, 0.3f);
}
static inline float hf_echo_tick(hf_echo* e, float x)
{
    const float wet = hf_delay_read(&e->line, e->time - 1.0f);
    hf_delay_write(&e->line, x + wet * e->feedback);
    return x + (wet - x) * e->mix;
}

/* ---- chorus (STK): two delay lines swept by slow sines, one per side --------------------- */

#define HF_CHORUS_SIZE 16384

typedef struct {
    float rate, base, depth, mix, right;
    hf_osc lfo[2];
    hf_delay line[2];
    float data[2][HF_CHORUS_SIZE];
} hf_chorus;

/* Delay in milliseconds (up to 50), sweep speed in Hz, depth and mix 0..1. */
static inline void hf_chorus_set(hf_chorus* c, float delay_ms, float speed, float depth, float mix)
{
    c->base = hf_clamp(delay_ms * 0.001f * c->rate, 2.0f, (float) (HF_CHORUS_SIZE / 2));
    hf_osc_freq(&c->lfo[0], speed);
    hf_osc_freq(&c->lfo[1], speed * 1.1111f);
    c->depth = depth;
    c->mix = mix;
}
static inline void hf_chorus_clear(hf_chorus* c)
{
    for (int i = 0; i < 2; ++i) {
        hf_delay_clear(&c->line[i]);
        hf_osc_clear(&c->lfo[i]);
    }
    c->right = 0;
}
static inline void hf_chorus_init(hf_chorus* c, float rate)
{
    c->rate = rate;
    for (int i = 0; i < 2; ++i) {
        hf_osc_init(&c->lfo[i], rate);
        hf_delay_init(&c->line[i], c->data[i], HF_CHORUS_SIZE);
    }
    hf_chorus_set(c, 20.0f, 0.2f, 0.05f, 0.5f);
    c->right = 0;
}
static inline float hf_chorus_tick(hf_chorus* c, float x)
{
    const float left = c->base * 0.707f * (1.0f + c->depth * hf_osc_sine(&c->lfo[0]));
    const float right = c->base * 0.5f * (1.0f - c->depth * hf_osc_sine(&c->lfo[1]));
    hf_delay_write(&c->line[0], x);
    hf_delay_write(&c->line[1], x);
    c->right = c->mix * (hf_delay_read(&c->line[1], right) - x) + x;
    return c->mix * (hf_delay_read(&c->line[0], left) - x) + x;
}

/* ---- pitch shifter (STK): two crossfading taps, 0.25..4 times the pitch ------------------ */

#define HF_PITCH_LENGTH 5024
#define HF_PITCH_SIZE 8192

typedef struct {
    float step, delay, mix;
    hf_delay line;
    float data[HF_PITCH_SIZE];
} hf_pitchshift;

/* ratio: 2 is an octave up, 0.5 an octave down. */
static inline void hf_pitchshift_set(hf_pitchshift* p, float ratio, float mix)
{
    p->step = 1.0f - ratio;
    if (ratio == 1.0f)
        p->delay = (float) (HF_PITCH_LENGTH / 2 + 12);
    p->mix = mix;
}
static inline void hf_pitchshift_clear(hf_pitchshift* p) { hf_delay_clear(&p->line); }
static inline void hf_pitchshift_init(hf_pitchshift* p, float rate)
{
    (void) rate;
    p->delay = 0;
    hf_delay_init(&p->line, p->data, HF_PITCH_SIZE);
    hf_pitchshift_set(p, 1.0f, 0.5f);
}
static inline float hf_pitchshift_tick(hf_pitchshift* p, float x)
{
    const float length = (float) HF_PITCH_LENGTH, half = (float) (HF_PITCH_LENGTH / 2);
    p->delay += p->step;
    while (p->delay >= length)
        p->delay -= length;
    while (p->delay < 0.0f)
        p->delay += length;
    float other = p->delay + half;
    if (other >= length)
        other -= length;
    const float fade = 0.5f * (cosf((float) (int) p->delay * (HF_TAU / length)) + 1.0f);
    const float fade_other = 0.5f * (cosf((float) (int) other * (HF_TAU / length)) + 1.0f);
    const float tap = hf_delay_tap(&p->line, (int) other);
    hf_delay_write(&p->line, x);
    const float wet = fade * tap + fade_other * hf_delay_read(&p->line, p->delay);
    return p->mix * wet + (1.0f - p->mix) * x;
}

/* ---- drive: soft clipping ---------------------------------------------------------------- */

/* amount 0 changes nothing, 1 is heavy. */
static inline float hf_drive(float x, float amount)
{
    const float gain = 1.0f + amount * amount * 30.0f;
    return gain * x / (1.0f + (gain - 1.0f) * fabsf(x));
}

/* ---- compressor -------------------------------------------------------------------------- */

typedef struct { float rate, threshold, ratio, attack, release, level, gain; } hf_compressor;

/* Threshold in dB, ratio like 4 (to 1), attack and release in seconds. .gain is what it applies. */
static inline void hf_compressor_set(hf_compressor* c, float threshold, float ratio, float attack, float release)
{
    c->threshold = threshold;
    c->ratio = ratio;
    c->attack = expf(-1.0f / fmaxf(1.0f, attack * c->rate));
    c->release = expf(-1.0f / fmaxf(1.0f, release * c->rate));
}
static inline void hf_compressor_clear(hf_compressor* c)
{
    c->level = 0;
    c->gain = 1;
}
static inline void hf_compressor_init(hf_compressor* c, float rate)
{
    c->rate = rate;
    hf_compressor_set(c, -18.0f, 4.0f, 0.005f, 0.1f);
    hf_compressor_clear(c);
}
/* key: what it listens to, the signal itself or a sidechain. */
static inline float hf_compressor_key(hf_compressor* c, float x, float key)
{
    const float in = fabsf(key);
    const float keep = in > c->level ? c->attack : c->release;
    c->level = keep * c->level + (1.0f - keep) * in;
    const float over = 20.0f * log10f(c->level + 1e-9f) - c->threshold;
    c->gain = over > 0.0f ? hf_db(over * (1.0f / c->ratio - 1.0f)) : 1.0f;
    return x * c->gain;
}
static inline float hf_compressor_tick(hf_compressor* c, float x) { return hf_compressor_key(c, x, x); }

/* ---- reverbs ----------------------------------------------------------------------------- */

static inline int hf_is_prime(int n)
{
    if (n % 2 == 0)
        return n == 2;
    for (int i = 3; i * i <= n; i += 2)
        if (n % i == 0)
            return 0;
    return 1;
}
/* A line length for this sample rate: STK takes the next odd prime. */
static inline int hf_prime_length(int length, float scale, int most)
{
    int n = (int) floorf(scale * (float) length);
    if (n % 2 == 0)
        ++n;
    while (!hf_is_prime(n))
        n += 2;
    return n < most ? n : most;
}
/* One allpass of the Schroeder reverbs. */
static inline float hf_allpass(hf_delay* line, int length, float x)
{
    const float delayed = hf_delay_tap(line, length);
    const float fed = 0.7f * delayed + x;
    hf_delay_write(line, fed);
    return -(0.7f * fed) + delayed;
}

/* PRCRev (Perry R. Cook): two allpasses, two combs. The cheapest. */
typedef struct {
    float rate, mix, right;
    int length[4];
    float comb[2];
    hf_delay line[4];
    float allpass_data[2][4096];
    float comb_data[2][10240];
} hf_prcrev;

/* t60: seconds until the tail is 60 dB down. */
static inline void hf_prcrev_set(hf_prcrev* r, float t60, float mix)
{
    for (int i = 0; i < 2; ++i)
        r->comb[i] = powf(10.0f, -3.0f * (float) r->length[i + 2] / (t60 * r->rate));
    r->mix = mix;
}
static inline void hf_prcrev_clear(hf_prcrev* r)
{
    for (int i = 0; i < 4; ++i)
        hf_delay_clear(&r->line[i]);
    r->right = 0;
}
static inline void hf_prcrev_init(hf_prcrev* r, float rate)
{
    static const int lengths[4] = { 341, 613, 1557, 2137 };
    r->rate = rate;
    for (int i = 0; i < 4; ++i) {
        const int most = i < 2 ? 4094 : 10238;
        r->length[i] = rate == 44100.0f ? lengths[i] : hf_prime_length(lengths[i], rate / 44100.0f, most);
        hf_delay_init(&r->line[i], i < 2 ? r->allpass_data[i] : r->comb_data[i - 2], i < 2 ? 4096 : 10240);
    }
    hf_prcrev_set(r, 1.0f, 0.3f);
    r->right = 0;
}
static inline float hf_prcrev_tick(hf_prcrev* r, float x)
{
    const float a = hf_allpass(&r->line[0], r->length[0], x);
    const float b = hf_allpass(&r->line[1], r->length[1], a);
    float out[2];
    for (int i = 0; i < 2; ++i) {
        hf_delay* line = &r->line[i + 2];
        hf_delay_write(line, b + r->comb[i] * hf_delay_tap(line, r->length[i + 2]));
        out[i] = r->mix * hf_delay_tap(line, r->length[i + 2]) + (1.0f - r->mix) * x;
    }
    r->right = out[1];
    return out[0];
}

/* JCRev (John Chowning): three allpasses, four damped combs. */
typedef struct {
    float rate, mix, right;
    int length[9];
    float comb[4], damp[4];
    hf_delay line[9];
    float comb_data[4][8192];
    float allpass_data[3][2048];
    float out_data[2][1024];
} hf_jcrev;

static inline void hf_jcrev_set(hf_jcrev* r, float t60, float mix)
{
    for (int i = 0; i < 4; ++i)
        r->comb[i] = powf(10.0f, -3.0f * (float) r->length[i] / (t60 * r->rate));
    r->mix = mix;
}
static inline void hf_jcrev_clear(hf_jcrev* r)
{
    for (int i = 0; i < 9; ++i)
        hf_delay_clear(&r->line[i]);
    for (int i = 0; i < 4; ++i)
        r->damp[i] = 0;
    r->right = 0;
}
static inline void hf_jcrev_init(hf_jcrev* r, float rate)
{
    static const int lengths[9] = { 1116, 1356, 1422, 1617, 225, 341, 441, 211, 179 };
    r->rate = rate;
    for (int i = 0; i < 9; ++i) {
        const int size = i < 4 ? 8192 : i < 7 ? 2048 : 1024;
        float* data = i < 4 ? r->comb_data[i] : i < 7 ? r->allpass_data[i - 4] : r->out_data[i - 7];
        r->length[i] = rate == 44100.0f ? lengths[i] : hf_prime_length(lengths[i], rate / 44100.0f, size - 2);
        hf_delay_init(&r->line[i], data, size);
    }
    hf_jcrev_set(r, 1.0f, 0.3f);
    for (int i = 0; i < 4; ++i)
        r->damp[i] = 0;
    r->right = 0;
}
static inline float hf_jcrev_tick(hf_jcrev* r, float x)
{
    float a = x;
    for (int i = 4; i < 7; ++i)
        a = hf_allpass(&r->line[i], r->length[i], a);
    float sum = 0;
    for (int i = 0; i < 4; ++i) {
        /* The damping: a one pole lowpass with its pole at 0.2. */
        r->damp[i] = 0.8f * (r->comb[i] * hf_delay_tap(&r->line[i], r->length[i])) + 0.2f * r->damp[i];
        const float fed = a + r->damp[i];
        hf_delay_write(&r->line[i], fed);
        sum += fed;
    }
    hf_delay_write(&r->line[7], sum);
    hf_delay_write(&r->line[8], sum);
    const float dry = (1.0f - r->mix) * x;
    r->right = 0.7f * (r->mix * hf_delay_tap(&r->line[8], r->length[8]) + dry);
    return 0.7f * (r->mix * hf_delay_tap(&r->line[7], r->length[7]) + dry);
}

/* NRev: six combs, then allpasses. Denser than the two above. */
typedef struct {
    float rate, mix, right, lowpass;
    int length[14];
    float comb[6];
    hf_delay line[14];
    float comb_data[6][18432];
    float allpass_data[8][4096];
} hf_nrev;

static inline void hf_nrev_set(hf_nrev* r, float t60, float mix)
{
    for (int i = 0; i < 6; ++i)
        r->comb[i] = powf(10.0f, -3.0f * (float) r->length[i] / (t60 * r->rate));
    r->mix = mix;
}
static inline void hf_nrev_clear(hf_nrev* r)
{
    for (int i = 0; i < 14; ++i)
        hf_delay_clear(&r->line[i]);
    r->lowpass = r->right = 0;
}
static inline void hf_nrev_init(hf_nrev* r, float rate)
{
    static const int lengths[14] = { 1433, 1601, 1867, 2053, 2251, 2399, 347, 113, 37, 59, 53, 43, 37, 29 };
    r->rate = rate;
    for (int i = 0; i < 14; ++i) {
        const int size = i < 6 ? 18432 : 4096;
        r->length[i] = hf_prime_length(lengths[i], rate / 25641.0f, size - 2);
        hf_delay_init(&r->line[i], i < 6 ? r->comb_data[i] : r->allpass_data[i - 6], size);
    }
    hf_nrev_set(r, 1.0f, 0.3f);
    r->lowpass = r->right = 0;
}
static inline float hf_nrev_tick(hf_nrev* r, float x)
{
    float sum = 0;
    for (int i = 0; i < 6; ++i) {
        hf_delay* line = &r->line[i];
        hf_delay_write(line, x + r->comb[i] * hf_delay_tap(line, r->length[i]));
        sum += hf_delay_tap(line, r->length[i]);
    }
    for (int i = 6; i < 9; ++i)
        sum = hf_allpass(&r->line[i], r->length[i], sum);
    r->lowpass = 0.7f * r->lowpass + 0.3f * sum;
    const float a = hf_allpass(&r->line[9], r->length[9], r->lowpass);
    const float left = hf_allpass(&r->line[10], r->length[10], a);
    const float right = hf_allpass(&r->line[11], r->length[11], a);
    const float dry = (1.0f - r->mix) * x;
    r->right = r->mix * right + dry;
    return r->mix * left + dry;
}

/* Freeverb (Jezar at Dreampoint, public domain), as in STK: eight combs, four allpasses a side. */
typedef struct {
    float room, damp, dry, wet, right;
    int length[24]; /* 8 combs left, 8 right, 4 allpasses left, 4 right */
    float low[16];
    hf_delay line[24];
    float comb_data[16][8192];
    float allpass_data[8][4096];
} hf_freeverb;

/* room, damp and mix 0..1. */
static inline void hf_freeverb_set(hf_freeverb* r, float room, float damp, float mix)
{
    float wet = 3.0f * mix, dry = 2.0f * (1.0f - mix);
    wet /= wet + dry;
    dry /= wet + dry;
    r->wet = wet;
    r->dry = dry;
    r->room = room * 0.28f + 0.7f;
    r->damp = damp * 0.4f;
}
static inline void hf_freeverb_clear(hf_freeverb* r)
{
    for (int i = 0; i < 24; ++i)
        hf_delay_clear(&r->line[i]);
    for (int i = 0; i < 16; ++i)
        r->low[i] = 0;
    r->right = 0;
}
static inline void hf_freeverb_init(hf_freeverb* r, float rate)
{
    static const int combs[8] = { 1617, 1557, 1491, 1422, 1356, 1277, 1188, 1116 };
    static const int allpasses[4] = { 225, 556, 441, 341 };
    const float scale = rate / 44100.0f;
    for (int i = 0; i < 24; ++i) {
        const int comb = i < 16, size = comb ? 8192 : 4096;
        const int base = comb ? combs[i % 8] : allpasses[i % 4];
        const int spread = (comb ? i >= 8 : i >= 20) ? 23 : 0;
        int length = (int) floorf(scale * (float) base) + spread;
        r->length[i] = length < size - 2 ? length : size - 2;
        hf_delay_init(&r->line[i], comb ? r->comb_data[i] : r->allpass_data[i - 16], size);
    }
    hf_freeverb_set(r, 0.75f, 0.25f, 0.3f);
    for (int i = 0; i < 16; ++i)
        r->low[i] = 0;
    r->right = 0;
}
static inline float hf_freeverb_tick(hf_freeverb* r, float x)
{
    const float in = (x + x) * 0.015f;
    float out[2] = { 0, 0 };
    for (int i = 0; i < 16; ++i) {
        hf_delay* line = &r->line[i];
        r->low[i] = (1.0f - r->damp) * hf_delay_tap(line, r->length[i] - 1) + r->damp * r->low[i];
        const float fed = in + r->room * r->low[i];
        hf_delay_write(line, fed);
        out[i / 8] += fed;
    }
    for (int i = 16; i < 24; ++i) {
        hf_delay* line = &r->line[i];
        float* side = &out[(i - 16) / 4];
        const float delayed = hf_delay_tap(line, r->length[i] - 1);
        const float fed = *side + 0.5f * delayed;
        hf_delay_write(line, fed);
        *side = -fed + 1.5f * delayed;
    }
    r->right = out[1] * r->wet + x * r->dry;
    return out[0] * r->wet + x * r->dry;
}

/* ---- instruments (STK physical models): note_on(hz, velocity), note_off, tick ------------ */

/* Plucked string (Karplus-Strong), down to 40 Hz. */
#define HF_PLUCK_SIZE 8192

typedef struct {
    float rate, gain, coeff, ap_out, zero, loop_out;
    int lag;
    hf_noise noise;
    hf_delay line;
    float data[HF_PLUCK_SIZE];
} hf_pluck;

static inline void hf_pluck_clear(hf_pluck* p)
{
    hf_delay_clear(&p->line);
    p->ap_out = p->zero = p->loop_out = 0;
}
static inline void hf_pluck_init(hf_pluck* p, float rate)
{
    p->rate = rate;
    p->gain = 0;
    p->coeff = 0;
    p->lag = 1;
    hf_noise_init(&p->noise);
    hf_delay_init(&p->line, p->data, HF_PLUCK_SIZE);
    hf_pluck_clear(p);
}
/* The string: an allpass interpolated delay of lag samples plus a fraction. */
static inline float hf_pluck_string(hf_pluck* p, float x)
{
    hf_delay_write(&p->line, x);
    p->ap_out = p->coeff * (hf_delay_tap(&p->line, p->lag) - p->ap_out) + hf_delay_tap(&p->line, p->lag + 1);
    return p->ap_out;
}
static inline void hf_pluck_note_on(hf_pluck* p, float hz, float velocity)
{
    /* The loop is the line, the filter (half a sample) and one sample of feedback. */
    const float length = hf_clamp(p->rate / hz - 1.5f, 1.5f, (float) (HF_PLUCK_SIZE - 4));
    p->lag = (int) (length - 0.5f);
    const float frac = length - (float) p->lag;
    p->coeff = (1.0f - frac) / (1.0f + frac);
    p->gain = 0.995f + hz * 0.000005f;
    if (p->gain >= 1.0f)
        p->gain = 0.99999f;
    const float pole = 0.999f - velocity * 0.15f;
    float pick = 0;
    for (int i = 0; (float) i < length; ++i) { /* fill one period with filtered noise */
        pick = (1.0f - pole) * (velocity * 0.5f * hf_noise_tick(&p->noise)) + pole * pick;
        hf_pluck_string(p, 0.6f * p->ap_out + pick);
    }
}
static inline void hf_pluck_note_off(hf_pluck* p) { p->gain = 0.5f; }
static inline float hf_pluck_tick(hf_pluck* p)
{
    const float in = p->ap_out * p->gain;
    const float filtered = 0.5f * in + 0.5f * p->zero;
    p->zero = in;
    return 3.0f * hf_pluck_string(p, filtered);
}

/* Clarinet: a reed and a tube. */
#define HF_CLARINET_SIZE 4096

typedef struct {
    float rate, length, value, target, speed, out_gain, zero, last;
    hf_noise noise;
    hf_osc vibrato;
    hf_delay bore;
    float data[HF_CLARINET_SIZE];
} hf_clarinet;

static inline void hf_clarinet_clear(hf_clarinet* c)
{
    hf_delay_clear(&c->bore);
    hf_osc_clear(&c->vibrato);
    c->value = c->target = c->zero = c->last = 0;
}
static inline void hf_clarinet_init(hf_clarinet* c, float rate)
{
    c->rate = rate;
    c->length = 100;
    c->speed = 0.001f;
    c->out_gain = 1;
    hf_noise_init(&c->noise);
    hf_osc_init(&c->vibrato, rate);
    hf_osc_freq(&c->vibrato, 5.735f);
    hf_delay_init(&c->bore, c->data, HF_CLARINET_SIZE);
    hf_clarinet_clear(c);
}
static inline void hf_clarinet_note_on(hf_clarinet* c, float hz, float velocity)
{
    c->length = hf_clamp(c->rate / hz * 0.5f - 0.5f - 1.0f, 1.0f, (float) (HF_CLARINET_SIZE - 3));
    c->target = 0.55f + velocity * 0.3f;
    c->speed = velocity * 0.005f;
    c->out_gain = velocity + 0.001f;
}
static inline void hf_clarinet_note_off(hf_clarinet* c)
{
    c->target = 0;
    c->speed = 0.005f;
}
static inline float hf_clarinet_tick(hf_clarinet* c)
{
    if (c->value < c->target)
        c->value = fminf(c->value + c->speed, c->target);
    else
        c->value = fmaxf(c->value - c->speed, c->target);
    float breath = c->value;
    breath += breath * 0.2f * hf_noise_tick(&c->noise);
    breath += breath * 0.1f * hf_osc_sine(&c->vibrato);
    const float back = 0.5f * c->last + 0.5f * c->zero;
    c->zero = c->last;
    const float difference = -0.95f * back - breath;
    const float reed = hf_clamp(0.7f - 0.3f * difference, -1.0f, 1.0f);
    hf_delay_write(&c->bore, breath + difference * reed);
    c->last = hf_delay_read(&c->bore, c->length);
    return c->last * c->out_gain;
}

/* Flute: a jet of air and a tube, down to 40 Hz. */
#define HF_FLUTE_SIZE 8192

typedef struct {
    float rate, bore_length, jet_length, pole, lowpass, dc_in, dc_out, last;
    float value, target, attack, decay, release, pressure, out_gain;
    int stage; /* 0 idle, 1 attack, 2 decay and sustain, 4 release */
    hf_noise noise;
    hf_osc vibrato;
    hf_delay bore, jet;
    float bore_data[HF_FLUTE_SIZE], jet_data[HF_FLUTE_SIZE];
} hf_flute;

static inline void hf_flute_clear(hf_flute* f)
{
    hf_delay_clear(&f->bore);
    hf_delay_clear(&f->jet);
    hf_osc_clear(&f->vibrato);
    f->lowpass = f->dc_in = f->dc_out = f->last = f->value = f->target = 0;
    f->stage = 0;
}
static inline void hf_flute_init(hf_flute* f, float rate)
{
    f->rate = rate;
    f->bore_length = 100;
    f->jet_length = 32;
    f->pole = 0.7f - 0.1f * 22050.0f / rate;
    f->attack = 0.001f;
    f->decay = 0.2f / (0.01f * rate);
    f->release = 0.001f;
    f->pressure = 0;
    f->out_gain = 1;
    hf_noise_init(&f->noise);
    hf_osc_init(&f->vibrato, rate);
    hf_osc_freq(&f->vibrato, 5.925f);
    hf_delay_init(&f->bore, f->bore_data, HF_FLUTE_SIZE);
    hf_delay_init(&f->jet, f->jet_data, HF_FLUTE_SIZE);
    hf_flute_clear(f);
}
static inline void hf_flute_note_on(hf_flute* f, float hz, float velocity)
{
    const float tube = hz * 0.66666f, w = HF_TAU * tube / f->rate;
    const float phase_delay = atan2f(f->pole * sinf(w), 1.0f - f->pole * cosf(w)) / w;
    f->bore_length = hf_clamp(f->rate / tube - phase_delay - 1.0f, 1.0f, (float) (HF_FLUTE_SIZE - 3));
    f->jet_length = f->bore_length * 0.32f;
    f->pressure = (1.1f + velocity * 0.2f) / 0.8f;
    f->attack = velocity * 0.02f;
    f->out_gain = velocity + 0.001f;
    f->target = 1;
    f->stage = 1;
}
static inline void hf_flute_note_off(hf_flute* f)
{
    f->release = 0.01f;
    f->target = 0;
    f->stage = 4;
}
static inline float hf_flute_tick(hf_flute* f)
{
    if (f->stage == 1) {
        f->value += f->attack;
        if (f->value >= f->target) {
            f->value = f->target;
            f->target = 0.8f;
            f->stage = 2;
        }
    } else if (f->stage == 2) {
        f->value = fmaxf(f->value - f->decay, f->target);
    } else if (f->stage == 4) {
        f->value -= f->release;
        if (f->value <= 0) {
            f->value = 0;
            f->stage = 0;
        }
    }
    float breath = f->pressure * f->value;
    const float noise = 0.15f * hf_noise_tick(&f->noise);
    breath += breath * (noise + 0.05f * hf_osc_sine(&f->vibrato));
    f->lowpass = (1.0f - f->pole) * f->last + f->pole * f->lowpass;
    const float reflected = -f->lowpass;
    hf_delay_write(&f->jet, breath - 0.5f * reflected);
    const float jet = hf_delay_read(&f->jet, f->jet_length);
    const float table = hf_clamp(jet * (jet * jet - 1.0f), -1.0f, 1.0f);
    f->dc_out = table - f->dc_in + 0.99f * f->dc_out;
    f->dc_in = table;
    hf_delay_write(&f->bore, f->dc_out + 0.5f * reflected);
    f->last = hf_delay_read(&f->bore, f->bore_length);
    return 0.3f * f->last * f->out_gain;
}

#ifdef __cplusplus
}
#endif

#endif
