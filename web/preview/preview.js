// The page side of the preview: audio graph, controls, and asking the server for new builds.
// The DSP itself runs in worklet.js, on the audio thread.
const $ = id => document.getElementById(id);
let context, node, source, fileBuffer, version = null, loads = 0;
const values = [0]; // parameter values, as the plugin would hold them

async function start() {
    $('start').disabled = true;
    context = new AudioContext();
    await context.audioWorklet.addModule('worklet.js');
    node = new AudioWorkletNode(context, 'hafen-dsp', {
        outputChannelCount: [2], channelCount: 2, channelCountMode: 'explicit' });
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
    play();
    poll();
}

function play() {
    if (!context) return;
    source?.stop();
    const choice = $('source').value;
    if (choice === 'tone') {
        source = new OscillatorNode(context, { type: 'sawtooth', frequency: 110 });
        source.connect(new GainNode(context, { gain: 0.2 })).connect(node);
    } else {
        let buffer = fileBuffer;
        if (choice === 'noise') {
            buffer = context.createBuffer(1, context.sampleRate, context.sampleRate);
            const samples = buffer.getChannelData(0);
            for (let i = 0; i < samples.length; i++) samples[i] = (Math.random() - 0.5) * 0.3;
        }
        source = new AudioBufferSourceNode(context, { buffer, loop: true });
        source.connect(node);
    }
    source.start();
}

// The preview plays the plugin's part for ui/hafen.js, which runs in the frame.
window.addEventListener('message', ({ source: from, origin, data }) => {
    if (from !== $('ui').contentWindow || origin !== location.origin || !data?.hafen) return;
    const { id, op, index, value } = data.hafen;
    if (op === 'set' && index < values.length) {
        values[index] = value;
        node?.port.postMessage({ param: index, value });
    }
    from.postMessage({ hafenReply: { id, result: { values: [...values] } } }, origin);
});

async function poll() {
    try {
        const latest = await (await fetch('version', { cache: 'no-store' })).text();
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

$('start').onclick = () => start().catch(error => $('status').textContent = String(error));
$('source').onchange = play;
$('file').onchange = async () => {
    const file = $('file').files[0];
    if (!file) return;
    if (!context) await start();
    fileBuffer = await context.decodeAudioData(await file.arrayBuffer());
    if (!$('source').querySelector('[value=file]'))
        $('source').add(new Option('Audio file', 'file'));
    $('source').value = 'file';
    play();
};
