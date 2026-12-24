// The blocks of lib/c/hafen_lib.h as C++ classes, in namespace hf.
//
//   static hf::Osc osc;  static hf::Svf filter;  static hf::Freeverb reverb;
//   osc.init(rate);  osc.freq(220);
//   float x = osc.saw() >> filter >> reverb;      // ">>" sends a sample through an effect
//
// Effects have tick(x); the stereo ones keep the other side in .right.
#pragma once
#include "hafen_lib.h"

namespace hf {

#define HF_BLOCK(Name, c)                                                   \
    struct Name : ::hf_##c {                                                \
        void init(float rate) { ::hf_##c##_init(this, rate); }              \
        void clear() { ::hf_##c##_clear(this); }

struct Noise : ::hf_noise {
    void init() { ::hf_noise_init(this); }
    float tick() { return ::hf_noise_tick(this); }
};

HF_BLOCK(Osc, osc)
    void freq(float hz) { ::hf_osc_freq(this, hz); }
    float sine() { return ::hf_osc_sine(this); }
    float saw() { return ::hf_osc_saw(this); }
    float square() { return ::hf_osc_square(this); }
    float triangle() { return ::hf_osc_triangle(this); }
};

HF_BLOCK(Adsr, adsr)
    void set(float attack, float decay, float sustain, float release) { ::hf_adsr_set(this, attack, decay, sustain, release); }
    void on() { ::hf_adsr_on(this); }
    void off() { ::hf_adsr_off(this); }
    bool active() const { return ::hf_adsr_active(this) != 0; }
    float tick() { return ::hf_adsr_tick(this); }
};

HF_BLOCK(OnePole, onepole)
    void set(float hz) { ::hf_onepole_set(this, hz); }
    float tick(float x) { return ::hf_onepole_tick(this, x); }
};

struct DcBlock : ::hf_dcblock {
    void init() { ::hf_dcblock_init(this); }
    void clear() { ::hf_dcblock_clear(this); }
    float tick(float x) { return ::hf_dcblock_tick(this, x); }
};

HF_BLOCK(Biquad, biquad)
    void set(int kind, float hz, float q = 0.707f, float db = 0.0f) { ::hf_biquad_set(this, kind, hz, q, db); }
    float tick(float x) { return ::hf_biquad_tick(this, x); }
};

HF_BLOCK(Svf, svf)
    void set(float hz, float q = 0.707f) { ::hf_svf_set(this, hz, q); }
    float tick(float x) { return ::hf_svf_tick(this, x); }
};

// Moog style ladder, 24 dB an octave: resonance 0..1 (near 1 it sings), drive 1 and up.
HF_BLOCK(Ladder, ladder)
    void set(float hz, float resonance, float drive = 1) { ::hf_ladder_set(this, hz, resonance, drive); }
    float tick(float x) { return ::hf_ladder_tick(this, x); }
};

// A delay line of N samples of its own.
template <int N>
struct Delay : ::hf_delay {
    float memory[N];
    void init() { ::hf_delay_init(this, memory, N); }
    void clear() { ::hf_delay_clear(this); }
    void write(float x) { ::hf_delay_write(this, x); }
    float tap(int n) const { return ::hf_delay_tap(this, n); }
    float read(float n) const { return ::hf_delay_read(this, n); }
};

HF_BLOCK(Echo, echo)
    void set(float time, float feedback, float mix) { ::hf_echo_set(this, time, feedback, mix); }
    float tick(float x) { return ::hf_echo_tick(this, x); }
};

HF_BLOCK(Chorus, chorus)
    void set(float delay_ms, float speed, float depth, float mix) { ::hf_chorus_set(this, delay_ms, speed, depth, mix); }
    float tick(float x) { return ::hf_chorus_tick(this, x); }
};

HF_BLOCK(PitchShift, pitchshift)
    void set(float ratio, float mix) { ::hf_pitchshift_set(this, ratio, mix); }
    float tick(float x) { return ::hf_pitchshift_tick(this, x); }
};

// Soft clipping: drive.amount = 0.5; then x >> drive.
struct Drive {
    float amount = 0;
    float tick(float x) const { return ::hf_drive(x, amount); }
};

HF_BLOCK(Compressor, compressor)
    void set(float threshold, float ratio, float attack, float release) { ::hf_compressor_set(this, threshold, ratio, attack, release); }
    float tick(float x) { return ::hf_compressor_tick(this, x); }
    float tick(float x, float key) { return ::hf_compressor_key(this, x, key); }
};

HF_BLOCK(PrcRev, prcrev)
    void set(float t60, float mix) { ::hf_prcrev_set(this, t60, mix); }
    float tick(float x) { return ::hf_prcrev_tick(this, x); }
};

HF_BLOCK(JcRev, jcrev)
    void set(float t60, float mix) { ::hf_jcrev_set(this, t60, mix); }
    float tick(float x) { return ::hf_jcrev_tick(this, x); }
};

HF_BLOCK(NRev, nrev)
    void set(float t60, float mix) { ::hf_nrev_set(this, t60, mix); }
    float tick(float x) { return ::hf_nrev_tick(this, x); }
};

HF_BLOCK(Freeverb, freeverb)
    void set(float room, float damp, float mix) { ::hf_freeverb_set(this, room, damp, mix); }
    float tick(float x) { return ::hf_freeverb_tick(this, x); }
};

#define HF_INSTRUMENT(Name, c)                                                             \
    HF_BLOCK(Name, c)                                                                      \
        void note_on(float hz, float velocity) { ::hf_##c##_note_on(this, hz, velocity); } \
        void note_off() { ::hf_##c##_note_off(this); }                                     \
        float tick() { return ::hf_##c##_tick(this); }                                     \
    };

HF_INSTRUMENT(Pluck, pluck)
HF_INSTRUMENT(Clarinet, clarinet)
HF_INSTRUMENT(Flute, flute)

#undef HF_INSTRUMENT
#undef HF_BLOCK

template <class Effect>
auto operator>>(float x, Effect& effect) -> decltype(effect.tick(x))
{
    return effect.tick(x);
}

} // namespace hf

// So that ">>" is found without "using namespace".
using hf::operator>>;
