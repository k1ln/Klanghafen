// node wclap_test.mjs <module.wasm> <gain|synth|effect>: a small WebCLAP host. It loads the module
// as a web page would, and checks audio, parameters, state and the page's messages.
import { readFileSync } from 'node:fs';
import { WASI } from 'node:wasi';

const [path, kind] = process.argv.slice(2);
const wasi = new WASI({ version: 'preview1' });
const { instance } = await WebAssembly.instantiate(readFileSync(path), wasi.getImportObject());
wasi.initialize(instance);
const { memory, malloc, clap_entry, __indirect_function_table: table } = instance.exports;

let failures = 0;
const check = (ok, what) => {
    console.log(`${what}: ${ok ? 'ok' : 'FAIL'}`);
    if (!ok) failures++;
};

// --- memory, little-endian; fresh views because memory can grow
const view = () => new DataView(memory.buffer);
const u32 = at => view().getUint32(at, true);
const f32 = at => view().getFloat32(at, true);
const f64 = at => view().getFloat64(at, true);
const setU32 = (at, v) => view().setUint32(at, v, true);
const alloc = bytes => {
    const at = malloc(bytes);
    new Uint8Array(memory.buffer, at, bytes).fill(0);
    return at;
};
const bytesAt = (at, length) => new Uint8Array(memory.buffer, at, length).slice();
const text = at => {
    const all = new Uint8Array(memory.buffer);
    return new TextDecoder().decode(all.slice(at, all.indexOf(0, at)));
};
const string = value => {
    const bytes = new TextEncoder().encode(value);
    const at = alloc(bytes.length + 1);
    new Uint8Array(memory.buffer, at).set(bytes);
    return at;
};

// --- calling: a function pointer is an index into the module's table
const call = (pointer, ...args) => table.get(pointer)(...args);
const method = (object, offset, ...args) => call(u32(object + offset), ...args);

// A JavaScript function as a pointer. The table only takes wasm functions, so each one is wrapped
// in a tiny module that imports and re-exports it. `signature` is 'params:result' with i = i32,
// I = i64, f = f32, d = f64.
const types = { i: 0x7f, I: 0x7e, f: 0x7d, d: 0x7c };
function hostFunction(signature, fn) {
    const [params, results] = signature.split(':').map(part => [...part].map(c => types[c]));
    const section = (id, body) => [id, body.length, ...body];
    const module = new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0,
        ...section(1, [1, 0x60, params.length, ...params, results.length, ...results]),
        ...section(2, [1, 1, 101, 1, 102, 0, 0]),  // import e.f
        ...section(7, [1, 1, 102, 0, 0])]);        // export f
    const wrapped = new WebAssembly.Instance(new WebAssembly.Module(module), { e: { f: fn } }).exports.f;
    const at = table.grow(1);
    table.set(at, wrapped);
    return at;
}
const struct = (...words) => {
    const at = alloc(words.length * 4);
    words.forEach((word, i) => setU32(at + 4 * i, word));
    return at;
};

// --- the host
const sent = []; // messages from the plugin to its page
const hostParams = struct(hostFunction('ii:', () => {}), hostFunction('iii:', () => {}), hostFunction('i:', () => {}));
const hostWebview = struct(hostFunction('iii:i', (_, at, size) => (sent.push(new TextDecoder().decode(bytesAt(at, size))), 1)));
const extensions = { 'clap.params': hostParams, 'clap.webview/3': hostWebview };
const getExtension = hostFunction('ii:i', (_, id) => extensions[text(id)] ?? 0);
const nothing = hostFunction('i:', () => {});
const name = string('wclap_test');
const host = struct(1, 2, 0, 0, name, name, name, name, getExtension, nothing, nothing, nothing);

let events = [];
const inEvents = struct(0, hostFunction('i:i', () => events.length), hostFunction('ii:i', (_, i) => events[i]));
const outEvents = struct(0, hostFunction('ii:i', () => 1));

function event(type, size, fill) {
    const at = alloc(size);
    setU32(at, size);
    view().setUint16(at + 10, type, true);
    fill(at);
    return at;
}
const paramEvent = (id, value) => event(5, 48, at => {
    setU32(at + 16, id);
    view().setInt32(at + 24, -1, true);
    for (const offset of [28, 30, 32]) view().setInt16(at + offset, -1, true);
    view().setFloat64(at + 40, value, true);
});
const noteEvent = (on, key) => event(on ? 0 : 1, 40, at => {
    view().setInt32(at + 16, -1, true);
    view().setInt16(at + 24, key, true);
    view().setFloat64(at + 32, 0.8, true);
});

// --- load
check(call(u32(clap_entry + 12), string('/plugin.wclap')) === 1, 'entry.init');
const factory = call(u32(clap_entry + 20), string('clap.plugin-factory'));
check(factory !== 0 && method(factory, 0, factory) === 1, 'one plugin');
const descriptor = method(factory, 4, factory, 0);
const pluginName = text(u32(descriptor + 16));
console.log(`plugin: ${pluginName}`);

const frames = 256;
function create() {
    const plugin = method(factory, 8, factory, host, u32(descriptor + 12));
    if (!plugin || !method(plugin, 8, plugin)) throw new Error('cannot create the plugin');
    const extension = id => method(plugin, 40, plugin, string(id));
    const params = extension('clap.params'), ports = extension('clap.audio-ports');

    // Buffers: every bus and channel of the plugin's ports.
    const buses = isInput => {
        const list = [];
        for (let i = 0; i < method(ports, 0, plugin, isInput); i++) {
            const info = alloc(512); // clap_audio_port_info: id, name[256], flags, channel_count, ..
            method(ports, 4, plugin, i, isInput, info);
            list.push(u32(info + 264));
        }
        return list;
    };
    const audio = counts => {
        const all = alloc(24 * counts.length || 4), channels = [];
        counts.forEach((count, bus) => {
            const pointers = struct(...Array.from({ length: count }, () => alloc(4 * frames)));
            for (let c = 0; c < count; c++) channels.push(u32(pointers + 4 * c));
            setU32(all + 24 * bus, pointers);
            setU32(all + 24 * bus + 8, count);
        });
        return { all, channels, buses: counts.length };
    };
    const inputs = audio(buses(1)), outputs = audio(buses(0));
    const process = struct(0, 0, frames, 0, inputs.all, outputs.all, inputs.buses, outputs.buses, inEvents, outEvents);

    check(method(plugin, 16, plugin, 48000, 1, frames) === 1, 'activate');
    method(plugin, 24, plugin);

    return {
        plugin, extension,
        params: Array.from({ length: method(params, 0, plugin) }, (_, i) => {
            const info = alloc(1320);
            method(params, 4, plugin, i, info);
            return { id: u32(info), min: f64(info + 1296), max: f64(info + 1304) };
        }),
        value(id) {
            const out = alloc(8);
            method(params, 8, plugin, id, out);
            return f64(out);
        },
        // Processes `blocks` blocks of constant input and answers the loudest output sample.
        run(blocks, input = 0.5, first = []) {
            let peak = 0;
            for (let block = 0; block < blocks; block++) {
                events = block ? [] : first;
                for (const at of inputs.channels)
                    for (let i = 0; i < frames; i++) view().setFloat32(at + 4 * i, input, true);
                method(plugin, 36, plugin, process);
                for (const at of outputs.channels)
                    for (let i = 0; i < frames; i++) peak = Math.max(peak, Math.abs(f32(at + 4 * i)));
            }
            return peak;
        },
    };
}

const plugin = create();

// --- the page: its files, and messages both ways
const webview = plugin.extension('clap.webview/3');
check(webview !== 0, 'has clap.webview');
const uri = alloc(256);
method(webview, 0, plugin.plugin, uri, 256);
for (const [file, type] of [[text(uri), 'text/html'], ['/hafen.js', 'text/javascript']]) {
    const mime = alloc(64);
    let size = 0;
    const stream = struct(0, hostFunction('iiI:I', (_, at, length) => (size += Number(length), length)));
    check(method(webview, 4, plugin.plugin, string(file), mime, 64, stream) === 1 && text(mime) === type && size > 100,
        `serves ${file}`);
}
const post = message => {
    const bytes = new TextEncoder().encode(message);
    const at = alloc(bytes.length);
    new Uint8Array(memory.buffer, at).set(bytes);
    return method(webview, 8, plugin.plugin, at, bytes.length);
};
check(post('1 params 0 0') === 1 && sent.at(-1).startsWith('1 {') && sent.at(-1).includes('"params"'), 'page gets the parameters');
const param = plugin.params[0];
check(post(`2 set ${param.id} ${param.max}`) === 1 && plugin.value(param.id) === param.max, 'page sets a parameter');
check(post('nonsense') === 0, 'refuses a broken message');

// Factory presets: the page's list, and loading one. A WebCLAP has no files to save its own in.
post('4 presets 0 0 ');
const presets = JSON.parse(sent.at(-1).slice(2));
check(presets.canSave === false && presets.user.length === 0, 'offers no saving');
if (presets.factory.length) {
    const before = plugin.params.map(p => plugin.value(p.id));
    post(`5 preset-load 0 0 ${presets.factory.at(-1)}`);
    check(JSON.parse(sent.at(-1).slice(2)).ok && plugin.params.some((p, i) => plugin.value(p.id) !== before[i]),
        `loads the preset "${presets.factory.at(-1)}"`);
    post(`6 preset-load 0 0 no such preset`);
    check(!JSON.parse(sent.at(-1).slice(2)).ok, 'refuses an unknown preset');
    for (const [i, p] of plugin.params.entries()) post(`7 set ${p.id} ${before[i]}`);
}

// --- state
const saved = [];
const out = struct(0, hostFunction('iiI:I', (_, at, length) => (saved.push(...bytesAt(at, Number(length))), length)));
const state = plugin.extension('clap.state');
check(method(state, 0, plugin.plugin, out) === 1 && saved.length > 8, 'saves state');
post(`3 set ${param.id} ${param.min}`);
let read = 0;
const into = struct(0, hostFunction('iiI:I', (_, at, length) => {
    const chunk = saved.slice(read, read + Number(length));
    new Uint8Array(memory.buffer, at).set(chunk);
    read += chunk.length;
    return BigInt(chunk.length);
}));
check(method(state, 4, plugin.plugin, into) === 1 && plugin.value(param.id) === param.max, 'loads state');

// --- audio
if (kind === 'gain') {
    // Two instances, each with its own DSP state: -6 dB and -12 dB, long enough to settle.
    const other = create();
    plugin.run(100, 0.5, [paramEvent(param.id, -6)]);
    other.run(100, 0.5, [paramEvent(other.params[0].id, -12)]);
    const [first, second] = [plugin.run(1), other.run(1)];
    check(Math.abs(first - 0.5 * 10 ** (-6 / 20)) < 1e-3, `-6 dB gives ${first.toFixed(4)}`);
    check(Math.abs(second - 0.5 * 10 ** (-12 / 20)) < 1e-3, `a second instance has its own -12 dB: ${second.toFixed(4)}`);
} else if (kind === 'synth') {
    plugin.run(1); // takes the parameters
    check(plugin.run(4) === 0, 'silent before a note');
    check(plugin.run(20, 0, [noteEvent(true, 69)]) > 0.01, 'sounds on note on');
    plugin.run(1000, 0, [noteEvent(false, 69)]);
    check(plugin.run(4) < 1e-4, 'silent after note off');
    // The page's own keys and its level meter.
    const level = () => (post('8 state 0 0'), JSON.parse(sent.at(-1).slice(2)).level);
    level(); // forget what was played so far
    post('9 note 69 0.8');
    const peak = plugin.run(20);
    check(peak > 0.01 && Math.abs(level()[0] - peak) < 0.01 * peak + 1e-3, `a key of the page sounds and shows: ${peak.toFixed(3)}`);
    post('10 note 69 0');
    plugin.run(1000);
    level();
    check(plugin.run(4) < 1e-4 && level()[0] < 1e-3, 'and stops when the page lets it go');
} else {
    const peak = plugin.run(100);
    check(Number.isFinite(peak), `processes, peak ${peak.toFixed(4)}`);
    post('8 state 0 0'); // the test plugin's hafen_display, as its page would get it
    const shown = JSON.parse(sent.at(-1).slice(2)).display;
    if (pluginName === 'Hafen Probe')
        check(shown?.length === 16 && shown[0] === 0.25 && shown[15] === 42, `its page sees the module's values: ${shown}`);
}

process.exit(failures ? 1 : 0);
