// Runs a DSP module (the contract in core/hafen_dsp.h) on the browser's audio thread.
class HafenDsp extends AudioWorkletProcessor {
    constructor() {
        super();
        this.dsp = null;
        this.params = new Map();
        this.peak = 0;
        this.blocks = 0;
        this.port.onmessage = ({ data }) => {
            if (data.wasm) this.load(data.wasm);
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
            for (const [index, value] of this.params) dsp.hafen_set_param(index, value);
            this.dsp = dsp;
            this.port.postMessage({ loaded: true });
        } catch (error) { // keep the previous module
            this.port.postMessage({ error: String(error) });
        }
    }

    process(inputs, outputs) {
        const input = inputs[0], output = outputs[0], frames = output[0].length;
        if (this.dsp) {
            try {
                // A view per block: the module's memory can grow and move.
                const channel = c => new Float32Array(this.dsp.memory.buffer, this.dsp.hafen_buffer(c), frames);
                for (let c = 0; c < 2; c++) {
                    const samples = input[c] ?? input[0];
                    if (samples) channel(c).set(samples);
                    else channel(c).fill(0);
                }
                this.dsp.hafen_process(frames);
                for (let c = 0; c < output.length; c++) output[c].set(channel(c));
            } catch (error) { // a crashed module is silent until the next build
                this.dsp = null;
                for (const samples of output) samples.fill(0);
                this.port.postMessage({ error: String(error) });
            }
        }
        for (const sample of output[0]) this.peak = Math.max(this.peak, Math.abs(sample));
        if (++this.blocks % 32 === 0) {
            this.port.postMessage({ peak: this.peak });
            this.peak = 0;
        }
        return true;
    }
}
registerProcessor('hafen-dsp', HafenDsp);
