// The page side of the preview: audio graph, controls, and asking the server for new builds.
// The DSP itself runs in worklet.js, on the audio thread.
const $ = id => document.getElementById(id);
let context, node, fileBuffer, plugin, version = null, loads = 0;
const playing = []; // the source of each input bus
const values = new Map(); // parameter values by id, as the plugin would hold them

const fetchText = async url => {
    const response = await fetch(url, { cache: 'no-store' });
    if (!response.ok) throw new Error(response.statusText);
    return response.text();
};

// plugin.json decides what the page shows. It is read before the plugin's page is loaded.
const ready = (async () => {
    const text = await fetchText('plugin.json');
    plugin = JSON.parse(text);
    for (const p of plugin.params) values.set(p.id, p.default);
    document.title = `${plugin.name}: preview`;
    $('inputRow').hidden = !plugin.inputs.length;
    $('sidechainRow').hidden = plugin.inputs.length < 2;
    $('keysRow').hidden = plugin.type !== 'instrument';
    [$('ui').width, $('ui').height] = plugin.window;
    $('ui').src = 'ui/index.html';
    // A changed plugin.json means other controls, buses or parameters.
    setInterval(async () => {
        if (await fetchText('plugin.json').catch(() => text) !== text) location.reload();
    }, 1000);
})();

async function start() {
    $('start').disabled = true;
    await ready;
    context = new AudioContext();
    await context.audioWorklet.addModule('worklet.js');
    const channels = buses => buses.map(bus => bus.channels);
    node = new AudioWorkletNode(context, 'hafen-dsp', {
        numberOfInputs: plugin.inputs.length,
        outputChannelCount: [Math.min(plugin.outputs[0].channels, 32)],
        processorOptions: { inputs: channels(plugin.inputs), outputs: channels(plugin.outputs) } });
    node.port.onmessage = ({ data }) => {
        if (data.loaded) $('status').textContent = `Loaded build ${++loads}.`;
        if (data.error) $('status').textContent = `DSP error: ${data.error}`;
        if (data.peak !== undefined) {
            const db = 20 * Math.log10(data.peak);
            $('meter').value = Math.max(db, -60);
            $('level').textContent = `${Number.isFinite(db) ? db.toFixed(1) : '-inf'} dB`;
        }
    };
    node.connect(context.destination);
    values.forEach((value, param) => node.port.postMessage({ param, value }));
    plugin.inputs.forEach((_, bus) => play(bus));
    poll();
}

function noise(seconds) {
    const buffer = context.createBuffer(1, context.sampleRate * seconds, context.sampleRate);
    const samples = buffer.getChannelData(0);
    for (let i = 0; i < samples.length; i++) samples[i] = (Math.random() - 0.5) * 0.3;
    return buffer;
}

// Short bursts twice a second, to see a sidechain work.
function pulses() {
    const buffer = context.createBuffer(1, context.sampleRate / 2, context.sampleRate);
    const samples = buffer.getChannelData(0);
    for (let i = 0; i < context.sampleRate * 0.1; i++)
        samples[i] = Math.sin(2 * Math.PI * 60 * i / context.sampleRate);
    return buffer;
}

// Bus 0 is the main input, bus 1 the sidechain.
function play(bus) {
    if (!context || !node || bus >= plugin.inputs.length) return;
    playing[bus]?.stop();
    playing[bus] = null;
    const choice = $(bus ? 'sidechain' : 'source').value;
    if (choice === 'none') return;
    let source;
    if (choice === 'tone') {
        source = new OscillatorNode(context, { type: 'sawtooth', frequency: 110 });
        source.connect(new GainNode(context, { gain: 0.2 })).connect(node, 0, bus);
    } else {
        const buffer = choice === 'noise' ? noise(1) : choice === 'pulse' ? pulses() : fileBuffer;
        source = new AudioBufferSourceNode(context, { buffer, loop: true });
        source.connect(node, 0, bus);
    }
    source.start();
    playing[bus] = source;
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
    // Factory presets only: the preview saves none.
    const factory = plugin.presets ?? [];
    const preset = op === 'preset-load' && factory.find(p => p.name === words.join(' '));
    if (preset)
        for (const p of plugin.params) {
            const wanted = preset.values[p.name] ?? p.default ?? 0;
            set(p.id, typeof wanted === 'string' ? p.labels.indexOf(wanted) : wanted);
        }
    const result = op === 'params'
        ? { name: plugin.name, instrument: plugin.type === 'instrument', params: plugin.params }
        : op.startsWith('preset')
            ? { factory: factory.map(p => p.name), user: [], canSave: false, ok: true }
            : { values: plugin.params.map(p => values.get(p.id)) };
    from.postMessage(new TextEncoder().encode(`${id} ${JSON.stringify(result)}`).buffer, origin);
});

async function poll() {
    try {
        const latest = await fetchText('version');
        if (latest !== version) {
            const wasm = await (await fetch('dsp.wasm', { cache: 'no-store' })).arrayBuffer();
            node.port.postMessage({ wasm }, [wasm]);
            version = latest;
        }
    } catch {
        $('status').textContent = 'The hafen dev command is not running.';
        version = null;
    }
    setTimeout(poll, 300);
}

// The keyboard of an instrument: two computer keyboard rows, C4 to C5.
const held = new Set();
function note(key, on) {
    if (on === held.has(key)) return;
    held[on ? 'add' : 'delete'](key);
    node?.port.postMessage({ note: { key, on } });
    $('keys').children[key - 60].classList.toggle('down', on);
}
[...'awsedftgyhujk'].forEach((letter, i) => {
    const key = 60 + i, button = document.createElement('button');
    button.textContent = letter.toUpperCase();
    button.className = [1, 3, 6, 8, 10].includes(i % 12) ? 'black' : '';
    button.onpointerdown = () => note(key, true);
    button.onpointerup = button.onpointerleave = () => note(key, false);
    $('keys').append(button);
    for (const [type, on] of [['keydown', true], ['keyup', false]])
        window.addEventListener(type, event => {
            if (plugin?.type === 'instrument' && !event.repeat && event.key.toLowerCase() === letter)
                note(key, on);
        });
});

$('start').onclick = () => start().catch(error => $('status').textContent = String(error));
$('source').onchange = () => play(0);
$('sidechain').onchange = () => play(1);
$('file').onchange = async () => {
    const file = $('file').files[0];
    if (!file) return;
    if (!context) await start();
    fileBuffer = await context.decodeAudioData(await file.arrayBuffer());
    if (!$('source').querySelector('[value=file]'))
        $('source').add(new Option('Audio file', 'file'));
    $('source').value = 'file';
    play(0);
};
