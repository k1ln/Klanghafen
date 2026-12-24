/*
 * THE DSP CONTRACT. The audio code of a plugin, in any language, implements this.
 *
 * It is built into one .wasm file that imports nothing and exports "memory" and:
 *
 *   hafen_prepare(f32 sample_rate)         Reset all audio state (delays, smoothing).
 *   hafen_buffer(i32 channel) -> i32       Address of HAFEN_MAX_FRAMES floats. 0 = left, 1 = right.
 *   hafen_set_param(i32 index, f32 value)  Plain value, e.g. dB. Not normalised.
 *   hafen_process(i32 frames)              Process both buffers in place, 1..HAFEN_MAX_FRAMES frames.
 *
 * Rules:
 *   - After hafen_prepare the host sends every parameter again, before the first process call.
 *     The first process call must use those values at once (no fade from the old ones).
 *   - hafen_buffer must return the same address until the next hafen_prepare.
 *   - hafen_set_param and hafen_process run on the audio thread: no allocation, locks or I/O.
 */
#ifndef HAFEN_DSP_H
#define HAFEN_DSP_H

#define HAFEN_MAX_FRAMES 1024

#ifdef __wasm__
#define HAFEN_EXPORT(name) __attribute__((export_name(name)))
#else
#define HAFEN_EXPORT(name)
#endif

#ifdef __cplusplus
extern "C" {
#endif

HAFEN_EXPORT("hafen_prepare") void hafen_prepare(float sample_rate);
HAFEN_EXPORT("hafen_buffer") float* hafen_buffer(int channel);
HAFEN_EXPORT("hafen_set_param") void hafen_set_param(int index, float value);
HAFEN_EXPORT("hafen_process") void hafen_process(int frames);

#ifdef __wasm__
void __wasm_call_ctors(void);
#endif

/* C and C++ only: call first in hafen_prepare, so global constructors run exactly once. */
static inline void hafen_run_constructors(void)
{
#ifdef __wasm__
    static int done;
    if (!done) {
        done = 1;
        __wasm_call_ctors();
    }
#endif
}

#ifdef __cplusplus
}
#endif
#endif
