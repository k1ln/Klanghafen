// Runs a DSP module (the contract in core/hafen_dsp.h) on the browser's audio thread.
class HafenDsp extends AudioWorkletProcessor {
    constructor({ processorOptions }) {
        super();
        this.layout = processorOptions; // channels of each input and output bus
        this.dsp = null;
        this.params = new Map();
        this.blocks = 0;
        this.port.onmessage = ({ data }) => {
            if (data.wasm) this.load(data.wasm);
            else if (data.note) this.note(data.note);
            else if (data.midi) this.dsp?.hafen_midi?.(...data.midi);
            else {
                this.params.set(data.param, data.value);
                this.dsp?.hafen_set_param(data.param, data.value);
            }
        };
    }

    load(bytes) {
        try {
            const dsp = new WebAssembly.Instance(new WebAssembly.Module(bytes), {}).exports;
            dsp.hafen_prepare(sampleRate);
            for (const [id, value] of this.params) dsp.hafen_set_param(id, value);
            this.dsp = dsp;
            this.port.postMessage({ loaded: true });
        } catch (error) { // keep the previous module
            this.port.postMessage({ error: String(error) });
        }
    }

    note({ key, on, velocity, channel }) {
        if (on) this.dsp?.hafen_note_on?.(key, channel, key, velocity);
        else this.dsp?.hafen_note_off?.(key, channel, key, 0);
    }

    process(inputs, outputs) {
        const output = outputs[0], frames = output[0].length;
        if (this.dsp) {
            try {
                // A view per block: the module's memory can grow and move.
                const view = address => new Float32Array(this.dsp.memory.buffer, address >>> 0, frames);
                this.layout.inputs.forEach((channels, bus) => {
                    for (let c = 0; c < channels; c++) {
                        const samples = inputs[bus]?.[c] ?? inputs[bus]?.[0];
                        const into = view(this.dsp.hafen_input(bus, c));
                        if (samples) into.set(samples);
                        else into.fill(0);
                    }
                });
                this.dsp.hafen_process(frames);
                // About 30 times a second: the module's values for its window.
                if (this.dsp.hafen_display && (this.blocks = (this.blocks + 1) % 12) === 0) {
                    const at = this.dsp.hafen_display() >>> 0;
                    this.port.postMessage({ display: Array.from(new Float32Array(this.dsp.memory.buffer, at, 16)) });
                }
                for (let c = 0; c < output.length; c++) {
                    output[c].set(view(this.dsp.hafen_output(0, c)));
                    // As in the plugin: what is no number is silence.
                    for (let i = 0; i < frames; i++) if (!Number.isFinite(output[c][i])) output[c][i] = 0;
                }
            } catch (error) { // a crashed module is silent until the next build
                this.dsp = null;
                for (const samples of output) samples.fill(0);
                this.port.postMessage({ error: String(error) });
            }
        }
        return true;
    }
}
registerProcessor('hafen-dsp', HafenDsp);
