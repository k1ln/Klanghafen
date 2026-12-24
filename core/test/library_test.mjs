// Every language's library must sound like the C one.
//   node core/test/library_test.mjs <c kit.wasm> <other kit.wasm>
// Each module plays one block at a time (parameter 0, see core/test/library/c/kit.c).
import { readFileSync } from 'node:fs';

export const names = ['sine', 'saw', 'square', 'triangle', 'adsr', 'onepole', 'dcblock',
    'biquad lowpass', 'biquad highpass', 'biquad bandpass', 'biquad notch', 'biquad peak',
    'biquad lowshelf', 'biquad highshelf', 'svf low', 'svf band', 'svf high', 'delay', 'echo',
    'chorus', 'pitchshift', 'drive', 'compressor', 'prcrev', 'jcrev', 'nrev', 'freeverb', 'pluck',
    'clarinet', 'flute', 'ladder'];
const RATE = 48000, LENGTH = RATE, BLOCK = 512;

function render(module, block) {
    const dsp = new WebAssembly.Instance(module, {}).exports;
    dsp.hafen_prepare(RATE);
    dsp.hafen_set_param(0, block);
    const out = [new Float32Array(LENGTH), new Float32Array(LENGTH)];
    for (let at = 0; at < LENGTH; at += BLOCK) {
        const frames = Math.min(BLOCK, LENGTH - at);
        dsp.hafen_process(frames);
        out.forEach((samples, c) => samples.set(new Float32Array(dsp.memory.buffer, dsp.hafen_output(0, c) >>> 0, frames), at));
    }
    return out;
}

const [reference, other] = process.argv.slice(2).map(file => new WebAssembly.Module(readFileSync(file)));
let failed = 0;
names.forEach((name, block) => {
    const expected = render(reference, block), got = render(other, block);
    let peak = 0, worst = 0, at = 0, side = 0;
    expected.forEach((samples, c) => samples.forEach((value, i) => {
        peak = Math.max(peak, Math.abs(value));
        const off = Math.abs(value - got[c][i]);
        if (!(off <= worst)) [worst, at, side] = [off, i, c]; // a NaN counts too
    }));
    if (!(peak > 0.01 && peak < 8)) {
        console.log(`${name}: the reference peaks at ${peak}`);
        failed++;
    }
    if (!(worst <= 0.002 * peak)) {
        console.log(`${name}: differs by ${worst} (peak ${peak.toFixed(3)}) at sample ${at}, channel ${side}: ` +
            `${got[side][at]} instead of ${expected[side][at]}`);
        failed++;
    }
});
console.log(failed ? `${failed} blocks differ` : `all ${names.length} blocks match`);
process.exit(failed ? 1 : 0);
