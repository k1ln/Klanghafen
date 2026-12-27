// Plays a plugin in the page: its .wasm on the audio thread (demo/worklet.js, the one "hafen dev"
// uses) and its own window in a frame, which talks to the plugin through ui/hafen.js.
//   <div class="demo" data-demo="lantern"></div>
let context, playing; // one AudioContext for the page, one demo sounding at a time

const element = (tag, attributes = {}, ...children) => {
    const made = document.createElement(tag);
    Object.assign(made, attributes);
    made.append(...children);
    return made;
};

// Something to feed an effect: plucked strings, made here, so that nothing has to be downloaded.
function strings(seconds = 6.4) {
    const rate = context.sampleRate, out = context.createBuffer(1, Math.round(rate * seconds), rate);
    const data = out.getChannelData(0);
    const keys = [50, 57, 62, 66, 69, 66, 62, 57, 47, 54, 59, 62, 66, 62, 59, 54];
    keys.forEach((key, n) => {
        const hz = 440 * 2 ** ((key - 69) / 12), period = Math.round(rate / hz);
        const line = Float32Array.from({ length: period }, () => Math.random() * 2 - 1);
        const start = Math.round(n * rate * seconds / keys.length);
        for (let i = 0, at = 0; i < rate * 2.2; i++, at = (at + 1) % period) {
            data[(start + i) % data.length] += line[at] * 0.22;
            line[at] = 0.498 * (line[at] + line[(at + 1) % period]);
        }
    });
    return out;
}

async function demo(root) {
    const slug = root.dataset.demo, base = `demo/${slug}/`;
    const plugin = await (await fetch(`${base}plugin.json`)).json();
    const instrument = plugin.type === 'instrument';
    const [width, height] = plugin.window;
    const values = new Map(plugin.params.map(p => [p.id, p.default]));
    let node, analyser, source, dry, wet, shown, loading, tune;

    const power = element('button', { className: 'btn small primary', type: 'button', textContent: '▶ Power on' });
    const meter = element('i');
    const controls = element('div', { className: 'controls' }, power);
    const select = element('select', { ariaLabel: 'Sound to play into the effect' },
        ...[['strings', 'Plucked strings'], ['noise', 'Noise bursts'], ['saw', 'Saw tone'], ['none', 'Silence']]
            .map(([value, textContent]) => element('option', { value, textContent })));
    const bypass = element('input', { type: 'checkbox' });
    const melody = element('button', { className: 'btn small', type: 'button', textContent: 'Play a tune' });
    if (instrument) controls.append(melody);
    else controls.append(element('label', {}, 'Input', select), element('label', {}, bypass, 'Bypass'));
    controls.append(element('div', { className: 'meter' }, meter));
    const frame = element('iframe', { src: `${base}ui/index.html`, title: `${plugin.name}: the plugin window`, width, height, loading: 'lazy' });
    const stage = element('div', { className: 'stage' }, frame);
    root.style.maxWidth = `${width}px`;
    root.replaceChildren(controls, stage, element('div', { className: 'note' },
        instrument ? 'The real plugin code, running in your browser. Play with the mouse or the keys A to K (Z, X: octave).'
            : 'The real plugin code, running in your browser. Turn the knobs while it plays.'));
    // The window keeps its size in pixels, and is scaled down where there is less room.
    new ResizeObserver(() => {
        const scale = Math.min(1, stage.clientWidth / width);
        frame.style.transform = `scale(${scale})`;
        stage.style.height = `${height * scale}px`;
    }).observe(stage);

    const send = message => node?.port.postMessage(message);
    const set = (param, value) => { values.set(param, value); send({ param, value }); };

    function feed() {
        source?.stop();
        source = null;
        if (instrument || !node || select.value === 'none') return;
        const rate = context.sampleRate;
        if (select.value === 'saw') source = new OscillatorNode(context, { type: 'sawtooth', frequency: 110 });
        else {
            let buffer;
            if (select.value === 'strings') buffer = strings();
            else {
                buffer = context.createBuffer(1, rate, rate);
                const data = buffer.getChannelData(0);
                for (let i = 0; i < rate * 0.05; i++) data[i] = (Math.random() * 2 - 1) * 0.6;
            }
            source = new AudioBufferSourceNode(context, { buffer, loop: true });
        }
        const level = new GainNode(context, { gain: select.value === 'saw' ? 0.15 : 0.8 });
        source.connect(level);
        level.connect(node);
        level.connect(dry);
        source.start();
    }

    async function start() {
        context ??= new AudioContext();
        context.resume();
        if (playing && playing !== stop) playing();
        playing = stop;
        context.ready ??= context.audioWorklet.addModule('demo/worklet.js');
        await context.ready;
        const channels = buses => (buses ?? []).map(bus => bus.channels);
        node = new AudioWorkletNode(context, 'hafen-dsp', {
            numberOfInputs: instrument ? 0 : 1, outputChannelCount: [2],
            processorOptions: { inputs: channels(plugin.inputs), outputs: channels(plugin.outputs) } });
        node.port.onmessage = ({ data }) => { if (data.display) shown = data.display; };
        values.forEach((value, param) => send({ param, value }));
        const wasm = await (await fetch(`${base}dsp.wasm`)).arrayBuffer();
        send({ wasm });
        wet = new GainNode(context);
        dry = new GainNode(context, { gain: 0 });
        analyser = new AnalyserNode(context, { fftSize: 2048 });
        node.connect(wet).connect(analyser);
        dry.connect(analyser);
        analyser.connect(context.destination);
        listen();
        feed();
        power.textContent = '■ Power off';
    }

    function stop() {
        clearInterval(tune);
        tune = null;
        melody.textContent = 'Play a tune';
        source?.stop();
        source = null;
        node?.disconnect();
        analyser?.disconnect();
        node = analyser = shown = null;
        meter.style.width = '0';
        power.textContent = '▶ Power on';
        if (playing === stop) playing = null;
    }

    const ensure = () => node ? Promise.resolve() : (loading ??= start().finally(() => { loading = null; }));
    const listen = () => {
        if (!wet) return;
        wet.gain.value = bypass.checked ? 0 : 1;
        dry.gain.value = bypass.checked ? 1 : 0;
    };
    power.onclick = () => node ? stop() : ensure();
    select.onchange = feed;
    bypass.onchange = listen;

    const note = (key, on, velocity = 0.8) => send({ note: { key, on, velocity, channel: 0 } });
    melody.onclick = async () => {
        await ensure();
        if (tune) {
            clearInterval(tune);
            tune = null;
            melody.textContent = 'Play a tune';
            return;
        }
        const chords = [[50, 57, 62, 65], [46, 53, 58, 62], [53, 57, 60, 65], [48, 55, 60, 64]];
        const order = [0, 1, 2, 3, 2, 1, 2, 3];
        let step = 0;
        const play = () => {
            const chord = chords[Math.floor(step / order.length) % chords.length];
            const key = chord[order[step % order.length]] + 12;
            note(key, true, step % 4 ? 0.6 : 0.9);
            setTimeout(() => note(key, false), 170);
            step++;
        };
        play();
        tune = setInterval(play, 210);
        melody.textContent = 'Stop the tune';
    };

    const samples = new Float32Array(2048);
    const peak = () => {
        if (!analyser) return 0;
        analyser.getFloatTimeDomainData(samples);
        return samples.reduce((most, s) => Math.max(most, Math.abs(s)), 0);
    };
    setInterval(() => { meter.style.width = `${Math.min(100, Math.max(0, 100 + 1.8 * 20 * Math.log10(peak() || 1e-9)))}%`; }, 60);

    // The page plays the plugin's part for ui/hafen.js, which runs in the frame.
    addEventListener('message', ({ source: from, data }) => {
        if (from !== frame.contentWindow || !(data instanceof ArrayBuffer)) return;
        const [id, op, param, value, ...words] = new TextDecoder().decode(data).split(' ');
        const factory = plugin.presets ?? [];
        if (op === 'set' && values.has(Number(param))) set(Number(param), Number(value));
        if (op === 'note' && instrument) {
            const on = Number(value) > 0;
            if (on) ensure().then(() => note(Number(param), true, Number(value)));
            else note(Number(param), false);
        }
        if (op === 'preset-load') {
            const preset = factory.find(p => p.name === words.join(' '));
            if (preset)
                for (const p of plugin.params) {
                    const wanted = preset.values[p.name] ?? p.default ?? 0;
                    set(p.id, typeof wanted === 'string' ? p.labels.indexOf(wanted) : wanted);
                }
        }
        const level = peak();
        const answer = op === 'params' ? { name: plugin.name, instrument, params: plugin.params }
            : op.startsWith('preset') ? { factory: factory.map(p => p.name), user: [], canSave: false, ok: true }
            : op === 'state' ? { values: plugin.params.map(p => values.get(p.id)), level: [level, level], display: shown ?? undefined }
            : { ok: false };
        from.postMessage(new TextEncoder().encode(`${id} ${JSON.stringify(answer)}`).buffer, '*');
    });
}

document.querySelectorAll('[data-demo]').forEach(demo);
