// The page of "hafen dev": the plugin's window, what to feed it, and what comes out.
// The DSP itself runs in worklet.js, on the audio thread. The code view is in code.js; with
// ?panel in the address (the VS Code extension) there is none.
import { scope } from './scope.js';

const $ = id => document.getElementById(id);
const panel = new URLSearchParams(location.search).has('panel');
let context, node, plugin, pluginText, fileBuffer, version = null, loads = 0;
let inputTap, outputTap, dry, wet, volume;
const playing = []; // the source of each input bus: { stop() }
const values = new Map(); // parameter values by id, as the plugin would hold them

const fetchText = async url => {
    const response = await fetch(url, { cache: 'no-store' });
    if (!response.ok) throw new Error(response.statusText);
    return response.text();
};

// plugin.json decides what the page shows. It is read before the plugin's page is loaded.
function show(text) {
    pluginText = text;
    plugin = JSON.parse(text);
    for (const p of plugin.params) if (!values.has(p.id)) values.set(p.id, p.default);
    document.title = `${plugin.name}: Klanghafen`;
    $('inputRow').hidden = !plugin.inputs.length;
    $('sidechainRow').hidden = plugin.inputs.length < 2;
    $('keysRow').hidden = plugin.type !== 'instrument';
    [$('ui').width, $('ui').height] = plugin.window;
    $('ui').src = 'ui/index.html';
}

const ready = (async () => {
    show(await fetchText('plugin.json'));
    // A changed plugin.json means other controls, buses or parameters.
    setInterval(async () => {
        const text = await fetchText('plugin.json').catch(() => pluginText);
        if (text === pluginText) return;
        release();
        show(text);
        if (context) connect();
    }, 1000);
})();

// The part of the audio graph that depends on plugin.json. Called again when it changes.
let shown; // the module's values for its window

function connect() {
    playing.splice(0).forEach(source => source?.stop());
    node?.disconnect();
    const channels = buses => buses.map(bus => bus.channels);
    node = new AudioWorkletNode(context, 'hafen-dsp', {
        numberOfInputs: plugin.inputs.length,
        outputChannelCount: [Math.min(plugin.outputs[0].channels, 32)],
        processorOptions: { inputs: channels(plugin.inputs), outputs: channels(plugin.outputs) } });
    node.port.onmessage = ({ data }) => {
        if (data.loaded) { $('status').textContent = `Loaded build ${++loads}.`; shown = undefined; }
        if (data.display) shown = data.display;
        if (data.error) $('status').textContent = `DSP error: ${data.error}`;
    };
    node.connect(wet);
    values.forEach((value, param) => node.port.postMessage({ param, value }));
    version = null; // send it the wasm
    plugin.inputs.forEach((_, bus) => play(bus));
}

async function start() {
    await ready;
    context = new AudioContext();
    await context.audioWorklet.addModule('worklet.js');
    // wet: the plugin's output; dry: its input, heard instead with "Bypass".
    wet = new GainNode(context);
    dry = new GainNode(context);
    volume = new GainNode(context);
    outputTap = new AnalyserNode(context, { fftSize: 16384 });
    inputTap = new AnalyserNode(context, { fftSize: 16384 });
    // The scope and the meter are before the volume: they show the plugin, not the speakers.
    wet.connect(outputTap);
    dry.connect(outputTap);
    outputTap.connect(volume).connect(context.destination);
    setInterval(level, 100);
    listen();
    connect();
    $('start').textContent = 'Stop audio';
    poll();
}

function listen() {
    if (!context) return;
    const bypass = $('bypass').checked && plugin.inputs.length > 0;
    wet.gain.value = bypass ? 0 : 1;
    dry.gain.value = bypass ? 1 : 0;
    volume.gain.value = Number($('volume').value);
}

const recent = new Float32Array(4096);
function peak() {
    outputTap?.getFloatTimeDomainData(recent);
    return recent.reduce((peak, sample) => Math.max(peak, Math.abs(sample)), 0);
}
// For hafen.onLevel in the plugin's page; the scope's signal is mixed, so both sides are the same.
const peaks = () => { const p = peak(); return [p, p]; };

function level() {
    const db = 20 * Math.log10(peak());
    $('meter').value = Math.max(db, -60);
    $('peak').textContent = `${Number.isFinite(db) ? db.toFixed(1) : '-inf'} dB`;
}

const hertz = () => 30 * Math.pow(200, Number($('pitch').value)); // 30 Hz to 6 kHz

function buffer(seconds, fill) {
    const made = context.createBuffer(1, Math.round(context.sampleRate * seconds), context.sampleRate);
    const samples = made.getChannelData(0);
    for (let i = 0; i < samples.length; i++) samples[i] = fill(i / context.sampleRate, i);
    return made;
}

const buffers = {
    noise: () => buffer(1, () => Math.random() * 2 - 1),
    clicks: () => buffer(0.5, (_, i) => i < 8 ? 1 : 0),
    // Short bursts twice a second, to see a sidechain work.
    pulse: () => buffer(0.5, time => time < 0.1 ? Math.sin(2 * Math.PI * 60 * time) * 5 : 0),
    // 20 Hz to 20 kHz in four seconds, each octave equally long.
    sweep: () => buffer(4, time => Math.sin(2 * Math.PI * 20 * 4 / Math.log(1000) * (Math.pow(1000, time / 4) - 1))),
    file: () => fileBuffer,
};

async function source(choice, into) {
    if (choice === 'mic') {
        const stream = await navigator.mediaDevices.getUserMedia(
            { audio: { echoCancellation: false, noiseSuppression: false, autoGainControl: false } });
        const made = new MediaStreamAudioSourceNode(context, { mediaStream: stream });
        made.connect(into);
        return { stop: () => { made.disconnect(); stream.getTracks().forEach(track => track.stop()); } };
    }
    const tone = choice === 'saw' || choice === 'sine';
    if (!tone && !buffers[choice]?.()) return null; // silence, or no file chosen yet
    const made = tone
        ? new OscillatorNode(context, { type: choice === 'saw' ? 'sawtooth' : 'sine', frequency: hertz() })
        : new AudioBufferSourceNode(context, { buffer: buffers[choice](), loop: true });
    made.connect(into);
    made.start();
    return { oscillator: tone ? made : null, stop: () => { made.stop(); made.disconnect(); into.disconnect(); } };
}

// Bus 0 is the main input, bus 1 the sidechain.
const wanted = [0, 0];
async function play(bus) {
    if (!context || !node || bus >= plugin.inputs.length) return;
    const turn = ++wanted[bus], target = node;
    playing[bus]?.stop();
    playing[bus] = null;
    const choice = $(bus ? 'sidechain' : 'source').value;
    const level = new GainNode(context, { gain: bus ? 0.2 : Number($('level').value) });
    let made;
    try {
        made = await source(choice, level);
    } catch (error) { // no microphone, or not allowed
        $('status').textContent = `No ${choice === 'mic' ? 'microphone' : 'sound'}: ${error.message}`;
        return;
    }
    if (turn !== wanted[bus] || target !== node) return made?.stop(); // chosen again meanwhile
    if (!made) return;
    level.connect(node, 0, bus);
    if (!bus) {
        level.connect(inputTap);
        level.connect(dry);
    }
    playing[bus] = { ...made, level, stop: () => { made.stop(); level.disconnect(); } };
}

function inputChoice() {
    const choice = $('source').value;
    $('pitchRow').hidden = choice !== 'saw' && choice !== 'sine';
    $('audioFile').hidden = choice !== 'file';
    $('micHint').hidden = choice !== 'mic';
    $('hertz').textContent = `${Math.round(hertz())} Hz`;
    play(0);
}

// The preview plays the plugin's part for ui/hafen.js, which runs in the frame.
window.addEventListener('message', async ({ source: from, origin, data }) => {
    if (from !== $('ui').contentWindow || origin !== location.origin || !(data instanceof ArrayBuffer)) return;
    await ready;
    const [id, op, param, value, ...words] = new TextDecoder().decode(data).split(' ');
    const set = (param, value) => {
        values.set(param, value);
        node?.port.postMessage({ param, value });
    };
    if (op === 'set' && values.has(Number(param))) set(Number(param), Number(value));
    if (op === 'note' && plugin.type === 'instrument') note(Number(param), Number(value) > 0, Number(value));
    // Factory presets only: the preview saves none.
    const factory = plugin.presets ?? [];
    const preset = op === 'preset-load' && factory.find(p => p.name === words.join(' '));
    if (preset)
        for (const p of plugin.params) {
            const wanted = preset.values[p.name] ?? p.default ?? 0;
            set(p.id, typeof wanted === 'string' ? p.labels.indexOf(wanted) : wanted);
        }
    // Replaceable code and what only an app needs: only in the plugin.
    const result = /^(load|document|sample|store|file|open|keep|compile)/.test(op)
        ? { ok: false, document: '', value: null, capacity: 0 }
        : op === 'params'
        ? { name: plugin.name, instrument: plugin.type === 'instrument', params: plugin.params }
        : op.startsWith('preset')
            ? { factory: factory.map(p => p.name), user: [], canSave: false, ok: true }
            : { values: plugin.params.map(p => values.get(p.id)), level: op === 'state' ? peaks() : undefined, display: shown };
    from.postMessage(new TextEncoder().encode(`${id} ${JSON.stringify(result)}`).buffer, origin);
});

async function poll() {
    const target = node;
    try {
        const latest = await fetchText('version');
        if (latest !== version) {
            const wasm = await (await fetch('dsp.wasm', { cache: 'no-store' })).arrayBuffer();
            target.port.postMessage({ wasm }, [wasm]);
            if (target === node) version = latest;
        }
    } catch {
        $('status').textContent = 'The hafen command is not running.';
        version = null;
    }
    setTimeout(poll, 300);
}

// The keyboard of an instrument: the computer keys A to K, one octave up from the lowest C.
const letters = 'awsedftgyhujk';
let lowest = 60;
const held = new Set();

function note(key, on, velocity = 0.8, channel = 0) {
    if (on === held.has(key)) return;
    held[on ? 'add' : 'delete'](key);
    node?.port.postMessage({ note: { key, on, velocity, channel } });
    $('keys').children[key - lowest]?.classList.toggle('down', on);
}

const release = () => [...held].forEach(key => note(key, false));

function octave(step) {
    release();
    lowest = Math.min(Math.max(lowest + 12 * step, 0), 108);
    [...$('keys').children].forEach((button, i) => button.textContent =
        i % 12 ? letters[i].toUpperCase() : `${letters[i].toUpperCase()} C${(lowest + i) / 12 - 1}`);
}

[...letters].forEach((_, i) => {
    const button = document.createElement('button');
    button.className = [1, 3, 6, 8, 10].includes(i % 12) ? 'black' : '';
    button.onpointerdown = () => note(lowest + i, true);
    button.onpointerup = button.onpointerleave = () => note(lowest + i, false);
    $('keys').append(button);
});
octave(0);

for (const [type, on] of [['keydown', true], ['keyup', false]])
    window.addEventListener(type, event => {
        // Typing into the code or a field plays nothing, and neither do shortcuts.
        if (event.target.closest?.('input, textarea, select') || event.metaKey || event.ctrlKey) return;
        if (plugin?.type !== 'instrument' || event.repeat) return;
        const key = event.key.toLowerCase();
        if (on && (key === 'z' || key === 'x')) octave(key === 'z' ? -1 : 1);
        const i = letters.indexOf(key);
        if (i >= 0 && key.length === 1) note(lowest + i, on);
    });
window.addEventListener('blur', release);

async function useMidi() {
    const access = await navigator.requestMIDIAccess();
    const attach = () => {
        for (const input of access.inputs.values())
            input.onmidimessage = ({ data: [status, data1 = 0, data2 = 0] }) => {
                const type = status & 0xf0, channel = status & 0x0f;
                if (type === 0x90 && data2) note(data1, true, data2 / 127, channel);
                else if (type === 0x80 || type === 0x90) note(data1, false, 0, channel);
                else if (status < 0xf0) node?.port.postMessage({ midi: [status, data1, data2] });
            };
        const names = [...access.inputs.values()].map(input => input.name);
        $('midiNote').textContent = names.length ? `Listening to ${names.join(', ')}` : 'No MIDI keyboard found.';
    };
    access.onstatechange = attach;
    attach();
}

$('start').onclick = async () => {
    const failed = error => $('status').textContent = String(error);
    if (!context) {
        $('start').disabled = true;
        await start().catch(failed);
        $('start').disabled = false;
    } else if (context.state === 'running') {
        release();
        await context.suspend();
        $('start').textContent = 'Start audio';
    } else {
        await context.resume();
        $('start').textContent = 'Stop audio';
    }
};
$('source').onchange = inputChoice;
$('sidechain').onchange = () => play(1);
$('bypass').onchange = $('volume').oninput = listen;
$('level').oninput = () => playing[0]?.level.gain.setValueAtTime(Number($('level').value), 0);
$('pitch').oninput = () => {
    $('hertz').textContent = `${Math.round(hertz())} Hz`;
    playing[0]?.oscillator?.frequency.setValueAtTime(hertz(), 0);
};
$('octaveDown').onclick = () => octave(-1);
$('octaveUp').onclick = () => octave(1);
$('midi').onclick = () => useMidi().catch(error => $('midiNote').textContent = `No MIDI: ${error.message}`);
$('audioFile').onchange = async () => {
    const file = $('audioFile').files[0];
    if (!file) return;
    if (!context) await start();
    fileBuffer = await context.decodeAudioData(await file.arrayBuffer());
    play(0);
};
inputChoice();
scope($('scope'), { view: $('view'), zoom: $('zoom'), freeze: $('freeze') }, () => outputTap && {
    input: plugin.inputs.length ? inputTap : null, output: outputTap, rate: context.sampleRate });

// What the last build said. The code view marks the lines.
let builds = -1, code = null;
async function watchBuild() {
    try {
        const state = JSON.parse(await fetchText('build'));
        if (state.n !== builds) {
            builds = state.n;
            $('build').className = state.ok ? '' : 'failed';
            $('build').textContent = !state.n ? 'Ready. Save a file and the new sound plays.' : state.ok
                ? 'Built: the new sound is playing.' : 'Build failed: the previous version keeps playing.';
            code?.built(state);
        }
    } catch { /* said by poll() */ }
    setTimeout(watchBuild, 400);
}

// Inside VS Code pages get no microphone and no MIDI keyboard. The panel's button opens a browser.
if (panel) {
    document.body.classList.add('panel');
    const mic = $('source').querySelector('[value=mic]');
    mic.disabled = true;
    mic.textContent = 'Microphone (browser only)';
    $('midi').disabled = true;
    $('midi').textContent = 'MIDI keyboard (browser only)';
} else code = await ready.then(async () => (await import('./code.js')).codeView(() => plugin));
watchBuild();
