/*
 * THE DSP CONTRACT. The audio code of a plugin, in any language, implements this.
 *
 * It is built into one .wasm file that imports nothing and exports "memory" and these functions.
 * Buses, channels and parameters are declared in the plugin's plugin.json.
 *
 * REQUIRED
 *   hafen_prepare(f32 sample_rate)        Reset all audio state (voices, delays, smoothing).
 *   hafen_input(i32 bus, i32 channel) -> i32    Address of HAFEN_MAX_FRAMES floats.
 *   hafen_output(i32 bus, i32 channel) -> i32   Address of HAFEN_MAX_FRAMES floats.
 *   hafen_set_param(i32 id, f32 value)    Plain value as in plugin.json, e.g. dB. Not normalised.
 *   hafen_process(i32 frames)             Read the inputs, fill the outputs, 1..HAFEN_MAX_FRAMES.
 *   hafen_input is only needed by a plugin with inputs.
 *
 * OPTIONAL: export the ones you need.
 *   hafen_reset()                         Silence now: drop voices and tails.
 *   hafen_note_on(i32 note_id, i32 channel, i32 key, f32 velocity)     velocity 0..1
 *   hafen_note_off(i32 note_id, i32 channel, i32 key, f32 velocity)
 *                                         note_id, channel or key -1: any.
 *   hafen_note_expression(i32 note_id, i32 channel, i32 key, i32 expression, f32 value)
 *                                         expression: HAFEN_EXPRESSION_*. note_id can be -1,
 *                                         then channel and key name the note.
 *   hafen_midi(i32 status, i32 data1, i32 data2)   Other MIDI: controllers, pitch bend, ...
 *   hafen_midi_out(i32 index) -> i64      MIDI made by the last process call. Asked with 0, 1, 2..
 *                                         until it returns -1: HAFEN_MIDI(frame, status, d1, d2).
 *   hafen_transport(f64 tempo, f64 beats, f64 seconds, i32 playing, i32 numerator, i32 denominator)
 *                                         The song position of the next process call.
 *   hafen_set_offline(i32 offline)        1 while the DAW renders faster or slower than real time.
 *   hafen_latency() -> i32                Delay of the output in samples.
 *   hafen_tail() -> i32                   Samples of sound after the input or last note ends.
 *                                         HAFEN_INFINITE_TAIL: forever.
 *   hafen_display() -> i32                Address of HAFEN_DISPLAY_SLOTS floats the module fills
 *                                         for its window: step lights, meters, envelope dots. The
 *                                         page gets them with hafen.onDisplay. Never reaches audio.
 *
 * Rules:
 *   - After hafen_prepare the host sends every parameter again, before the first process call.
 *     The first process call must use those values at once (no fade from the old ones).
 *   - The host splits its blocks, so a parameter change or a note falls exactly between two
 *     process calls. Apply it at the start of the next one: that is sample accurate.
 *   - hafen_input and hafen_output must return the same address until the next hafen_prepare.
 *   - Everything but hafen_prepare runs on the audio thread: no allocation, locks or I/O.
 */
#ifndef HAFEN_DSP_H
#define HAFEN_DSP_H

#define HAFEN_MAX_FRAMES 1024
#define HAFEN_INFINITE_TAIL 0x7fffffff
#define HAFEN_DISPLAY_SLOTS 16

#define HAFEN_EXPRESSION_VOLUME 0     /* gain factor 0..4 */
#define HAFEN_EXPRESSION_PAN 1        /* 0 left, 0.5 centre, 1 right */
#define HAFEN_EXPRESSION_TUNING 2     /* semitones, -120..120 */
#define HAFEN_EXPRESSION_VIBRATO 3    /* 0..1, like the next two */
#define HAFEN_EXPRESSION_EXPRESSION 4
#define HAFEN_EXPRESSION_BRIGHTNESS 5
#define HAFEN_EXPRESSION_PRESSURE 6

#define HAFEN_MIDI(frame, status, data1, data2) \
    (((long long) (frame) << 32) | ((status) << 16) | ((data1) << 8) | (data2))

#ifdef __wasm__
#define HAFEN_EXPORT(name) __attribute__((export_name(name)))
#else
#define HAFEN_EXPORT(name)
#endif

#ifdef __cplusplus
extern "C" {
#endif

HAFEN_EXPORT("hafen_prepare") void hafen_prepare(float sample_rate);
HAFEN_EXPORT("hafen_input") float* hafen_input(int bus, int channel);
HAFEN_EXPORT("hafen_output") float* hafen_output(int bus, int channel);
HAFEN_EXPORT("hafen_set_param") void hafen_set_param(int id, float value);
HAFEN_EXPORT("hafen_process") void hafen_process(int frames);

/* Optional. */
HAFEN_EXPORT("hafen_reset") void hafen_reset(void);
HAFEN_EXPORT("hafen_note_on") void hafen_note_on(int note_id, int channel, int key, float velocity);
HAFEN_EXPORT("hafen_note_off") void hafen_note_off(int note_id, int channel, int key, float velocity);
HAFEN_EXPORT("hafen_note_expression")
void hafen_note_expression(int note_id, int channel, int key, int expression, float value);
HAFEN_EXPORT("hafen_midi") void hafen_midi(int status, int data1, int data2);
HAFEN_EXPORT("hafen_midi_out") long long hafen_midi_out(int index);
HAFEN_EXPORT("hafen_transport")
void hafen_transport(double tempo, double beats, double seconds, int playing, int numerator, int denominator);
HAFEN_EXPORT("hafen_set_offline") void hafen_set_offline(int offline);
HAFEN_EXPORT("hafen_latency") int hafen_latency(void);
HAFEN_EXPORT("hafen_tail") int hafen_tail(void);
HAFEN_EXPORT("hafen_display") float* hafen_display(void);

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
