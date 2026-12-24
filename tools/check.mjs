// Runs a plugin's .wasm without a DAW and says what comes out: "hafen check" uses it, so that a
// person or an AI can tell whether audio code works without listening.
//
//   node tools/check.mjs <plugin.wasm> [--wav out.wav]      plugin.json (normalised) on stdin\n//   node tools/check.mjs <plugin.wasm> --plugin file.json   the same for ctest: exit code 1 if not ok
import { readFileSync, writeFileSync } from 'node:fs';

const RATE = 48000, BLOCK = 512;
const [wasmFile, ...rest] = process.argv.slice(2);
const option = name => rest.includes(name) ? rest[rest.indexOf(name) + 1] : null;
const wavFile = option('--wav'), pluginFile = option('--plugin');
const plugin = JSON.parse(readFileSync(pluginFile ?? 0, 'utf8'));
const instrument = plugin.type === 'instrument';
const errors = [], warnings = [], notes = [];
const module = new WebAssembly.Module(readFileSync(wasmFile));

const lowest = p => p.labels ? 0 : p.min;
const highest = p => p.labels ? p.labels.length - 1 : p.max;

// The same noise every time, so that two runs can be compared.
function noise(i) {
    const x = Math.sin((i + 1) * 12.9898) * 43758.5453;
    return (x - Math.floor(x)) * 2 - 1;
}

// One new instance, played for "seconds". An effect hears a 440 Hz sine, then noise, then nothing;
// an instrument gets the note A4 and lets it go.
function play(overrides, seconds) {
    const dsp = new WebAssembly.Instance(module, {}).exports;
    for (const name of ['memory', 'hafen_prepare', 'hafen_output', 'hafen_set_param', 'hafen_process',
                        ...plugin.inputs.length ? ['hafen_input'] : [],
                        ...instrument ? ['hafen_note_on', 'hafen_note_off'] : []])
        if (!dsp[name]) throw new Error(`the module does not export ${name} (core/hafen_dsp.h)`);
    dsp.hafen_prepare(RATE);
    for (const p of plugin.params) dsp.hafen_set_param(p.id, overrides[p.id] ?? p.default);

    const total = Math.round(RATE * seconds), third = Math.round(total / 3);
    const release = Math.round(total / 2);
    const out = Array.from({ length: plugin.outputs[0].channels }, () => new Float32Array(total));
    const view = (address, frames) => new Float32Array(dsp.memory.buffer, address >>> 0, frames);
    let busy = 0;
    if (instrument) dsp.hafen_note_on(1, 0, 69, 0.8);
    for (let at = 0, frames; at < total; at += frames) {
        frames = Math.min(BLOCK, total - at, instrument && at < release ? release - at : total);
        if (instrument && at === release) dsp.hafen_note_off(1, 0, 69, 0);
        plugin.inputs.forEach((bus, b) => {
            for (let c = 0; c < bus.channels; c++) {
                const into = view(dsp.hafen_input(b, c), frames);
                for (let i = 0; i < frames; i++) {
                    const t = at + i;
                    into[i] = b ? 0 : t < third ? 0.25 * Math.sin(2 * Math.PI * 440 * t / RATE)
                        : t < 2 * third ? 0.25 * noise(t) : 0;
                }
            }
        });
        const started = performance.now();
        dsp.hafen_process(frames);
        busy += performance.now() - started;
        out.forEach((samples, c) => samples.set(view(dsp.hafen_output(0, c), frames), at));
    }
    return { out, cpu: busy / (seconds * 1000), latency: dsp.hafen_latency?.() ?? 0 };
}

const db = value => value > 0 ? Math.round(200 * Math.log10(value)) / 10 : null;

function measure(out, from = 0, to = out[0].length) {
    let peak = 0, sum = 0, mean = 0, bad = 0;
    for (const samples of out)
        for (let i = from; i < to; i++) {
            const s = samples[i];
            if (!Number.isFinite(s)) { bad++; continue; }
            peak = Math.max(peak, Math.abs(s));
            sum += s * s;
            mean += s;
        }
    const count = (to - from) * out.length;
    return { peak, rms: Math.sqrt(sum / count), dc: mean / count, bad };
}

function wav(file, out) {
    const channels = out.length, frames = out[0].length;
    const bytes = Buffer.alloc(44 + frames * channels * 2);
    bytes.write('RIFF', 0);
    bytes.writeUInt32LE(bytes.length - 8, 4);
    bytes.write('WAVEfmt ', 8);
    bytes.writeUInt32LE(16, 16);
    bytes.writeUInt16LE(1, 20);
    bytes.writeUInt16LE(channels, 22);
    bytes.writeUInt32LE(RATE, 24);
    bytes.writeUInt32LE(RATE * channels * 2, 28);
    bytes.writeUInt16LE(channels * 2, 32);
    bytes.writeUInt16LE(16, 34);
    bytes.write('data', 36);
    bytes.writeUInt32LE(frames * channels * 2, 40);
    for (let i = 0; i < frames; i++)
        for (let c = 0; c < channels; c++)
            bytes.writeInt16LE(Math.round(Math.min(Math.max(out[c][i] || 0, -1), 1) * 32767),
                44 + (i * channels + c) * 2);
    writeFileSync(file, bytes);
}

const sound = {};
try {
    const { out, cpu, latency } = play({}, 3);
    const all = measure(out);
    Object.assign(sound, { peak_db: db(all.peak), rms_db: db(all.rms), cpu_percent: Math.round(cpu * 1000) / 10,
                           latency_samples: latency });
    if (all.bad) errors.push(`${all.bad} output samples are not numbers (NaN or infinite)`);
    else if (all.peak < 1e-5)
        errors.push(instrument ? 'silent although a note was played' : 'silent although sound went in');
    if (all.peak > 1) warnings.push(`louder than full scale: peak ${db(all.peak)} dB`);
    if (Math.abs(all.dc) > 0.01) warnings.push(`constant offset (DC) of ${all.dc.toFixed(3)}`);
    if (instrument) {
        const end = measure(out, out[0].length - RATE / 10);
        sound.level_at_end_db = db(end.rms);
        if (end.rms > 1e-3 && end.rms > all.rms / 4)
            warnings.push('still loud 1.4 s after the note was let go');
    }
    if (wavFile) wav(wavFile, out);

    // Each parameter at both ends, the others at their defaults.
    for (const p of plugin.params) {
        const ends = [lowest(p), highest(p)].map(value => {
            const result = play({ [p.id]: value }, 0.6).out;
            const m = measure(result);
            if (m.bad) errors.push(`${p.name} = ${value}: output is not a number`);
            else if (m.peak > 16) warnings.push(`${p.name} = ${value}: peak ${db(m.peak)} dB`);
            return result;
        });
        if (ends[0].every((samples, c) => samples.every((s, i) => Math.abs(s - ends[1][c][i]) < 1e-6)))
            notes.push(`${p.name} changed nothing in this test`);
    }
} catch (error) {
    errors.push(error instanceof WebAssembly.RuntimeError ? `the module crashed: ${error.message}` : error.message);
}

console.log(JSON.stringify({ ok: !errors.length, errors, warnings, notes, sound }));
if (pluginFile && errors.length) process.exitCode = 1;
