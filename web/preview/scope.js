// Draws what goes into and comes out of the plugin: its waveform or its spectrum.
export function scope(canvas, controls, analysers) {
    const paint = canvas.getContext('2d');
    const data = new Map(); // analyser -> samples, kept while frozen

    const read = (analyser, spectrum) => {
        const length = spectrum ? analyser.frequencyBinCount : analyser.fftSize;
        let samples = data.get(analyser);
        if (samples?.length !== length) data.set(analyser, samples = new Float32Array(length));
        if (spectrum) analyser.getFloatFrequencyData(samples);
        else analyser.getFloatTimeDomainData(samples);
        return samples;
    };

    // Starting at a rising zero crossing keeps a steady tone still.
    const trigger = (samples, count) => {
        for (let i = samples.length - count - 1; i > 0; i--)
            if (samples[i - 1] <= 0 && samples[i] > 0) return i;
        return samples.length - count;
    };

    function line(points, color, x, y) {
        paint.strokeStyle = color;
        paint.beginPath();
        for (let i = 0; i < points.length; i++) paint.lineTo(x(i), y(points[i]));
        paint.stroke();
    }

    function draw() {
        requestAnimationFrame(draw);
        if (controls.freeze.checked) return;
        const { width, height } = canvas;
        paint.clearRect(0, 0, width, height);
        paint.lineWidth = 1.5;
        paint.strokeStyle = '#26333f';
        paint.beginPath(); // the zero line of the waveform
        if (controls.view.value === 'wave') {
            paint.moveTo(0, height / 2);
            paint.lineTo(width, height / 2);
        }
        paint.stroke();
        const found = analysers();
        if (!found) return;
        const { input, output, rate } = found;
        controls.zoom.disabled = controls.view.value === 'spectrum';
        if (controls.view.value === 'spectrum') {
            const nyquist = rate / 2;
            // 20 Hz on the left, half the sample rate on the right, each octave equally wide; 0 to -100 dB.
            const x = i => Math.log(Math.max((i / output.frequencyBinCount) * nyquist, 20) / 20) /
                Math.log(nyquist / 20) * width;
            const y = db => Math.min(Math.max(-db / 100, 0), 1) * height;
            if (input) line(read(input, true), '#6b7d8d', x, y);
            line(read(output, true), '#5cc8ff', x, y);
            return;
        }
        const count = Math.min(Math.round(rate * controls.zoom.value / 1000), output.fftSize);
        const out = read(output, false), from = trigger(out, count);
        const x = i => i / (count - 1) * width;
        const y = value => (0.5 - value * 0.48) * height;
        if (input) line(read(input, false).subarray(from, from + count), '#6b7d8d', x, y);
        line(out.subarray(from, from + count), '#5cc8ff', x, y);
    }
    draw();
}
