// The page's connection to the plugin, the same file in the DAW, the browser preview and a
// WebCLAP host.
//
//   await hafen.info()              { name, instrument, params } from plugin.json
//   hafen.set(id, value)            change the parameter with this id
//   hafen.begin(id), hafen.end(id)  around a drag, so the DAW records one gesture
//   hafen.onChange((id, value) => ...)  called at the start and when a value changes
//   hafen.note(key, velocity)       an instrument plays MIDI key 0..127; velocity 0 lets it go
//   hafen.onLevel(([left, right]) => ...)  the output's peak, about 30 times a second (not in LV2)
//   hafen.onDisplay(values => ...)  the 16 numbers of a module with hafen_display (not in LV2)
//
// Plugins with "pool" in plugin.json can change their audio code while they run (docs/pool.md):
//   await hafen.load(wasm, params)  a module (bytes) and its parameters, as in plugin.json
//   await hafen.document(), hafen.setDocument(text)  the app's own text in the DAW project
//   hafen.onCode(() => ...)         the code changed: hafen.info() has the new parameters. Without
//                                   a listener the page reloads.
//   await hafen.loadSample(channels, sampleRate, name)  sound for the code, a Float32Array per
//                                   channel, kept in the DAW project; await hafen.sample() reads it
//   await hafen.store.get(key), .set(key, value)  settings on this computer
//   hafen.saveFile(name, data, { ask }), hafen.openURL(url), hafen.keepAlive()
//   await hafen.hostMenu(id, x, y), hafen.hostMenuPick(id, action)   the DAW's menu of a knob
//   await hafen.compilers()                       the languages of the installed compiler pack
//   await hafen.exportProduct({ name, vendor, document })   a locked copy, a plugin of its own
//   await hafen.compile(language, { 'main.c': source })  { ok, wasm, log }, for hafen.load
//
//   await hafen.presets()   { factory: [names], user: [names], canSave }
//   await hafen.loadPreset(name, user), hafen.savePreset(name), hafen.deletePreset(name)
//                           user presets; each answers like presets(), plus ok
(() => {
    // The browser preview and WebCLAP hosts show the UI in a frame and pass bytes back and forth:
    // "<call> <op> <id> <value> <text>" out, "<call> <JSON result>" back.
    const framed = window.parent !== window;
    const waiting = new Map();
    let calls = 0;

    if (framed)
        window.addEventListener('message', ({ source, data }) => {
            if (source !== window.parent || !(data instanceof ArrayBuffer)) return;
            const text = new TextDecoder().decode(data), space = text.indexOf(' ');
            const id = Number(text.slice(0, space));
            waiting.get(id)?.(JSON.parse(text.slice(space + 1)));
            waiting.delete(id);
        });

    // In the DAW the plugin adds window.hafenCall, which can be just after this script runs.
    const ready = new Promise(resolve => (function check() {
        if (framed || window.hafenCall) resolve();
        else setTimeout(check, 10);
    })());

    async function call(op, param = 0, value = 0, text = '') {
        await ready;
        if (!framed) return window.hafenCall(op, param, value, text);
        return new Promise(resolve => {
            const id = ++calls;
            waiting.set(id, resolve);
            // Any origin: the host's page need not share ours, and nothing here is secret.
            window.parent.postMessage(new TextEncoder().encode(`${id} ${op} ${param} ${value} ${text}`).buffer, '*');
        });
    }

    const listeners = [], levels = [], displays = [], shown = new Map(), held = new Set();
    let info = call('params');
    let stamp, code, polls = 0, loading = false;
    const codeListeners = [];

    function codeChanged() {
        info = call('params');
        shown.clear();
        if (codeListeners.length) codeListeners.forEach(listener => listener());
        else if (!loading) location.reload();
    }

    // Text crosses to the plugin on one line.
    const base64 = bytes => {
        let text = '';
        for (let at = 0; at < bytes.length; at += 0x8000) text += String.fromCharCode(...bytes.subarray(at, at + 0x8000));
        return btoa(text);
    };
    const utf8 = text => base64(new TextEncoder().encode(text));
    const describe = params => params.map(p => {
        const clean = text => String(text ?? '').replace(/[\t\n|]/g, ' ');
        const labels = p.labels ?? [];
        const [min, max] = labels.length ? [0, labels.length - 1] : [p.min, p.max];
        return [p.id, min, max, p.default ?? min, p.steps || labels.length ? 1 : 0,
                clean(p.name), clean(p.unit), labels.map(clean).join('|')].join('\t');
    }).join('\n');

    async function poll() {
        try {
            const { params, code: built } = await info;
            code ??= built; // the version of the audio code, in plugins with a pool
            const { values, level, display, code: now } = await call('state'); // values in the order of params
            if (now !== code) {
                code = now;
                codeChanged();
                throw 'new code';
            }
            if (level) for (const listener of levels) listener(level);
            if (display) for (const listener of displays) listener(display);
            values.forEach((value, index) => {
                const id = params[index]?.id;
                if (id === undefined || value === shown.get(id) || held.has(id)) return;
                shown.set(id, value);
                for (const listener of listeners) listener(id, value);
            });
            if (polls++ % 10 === 0) { // development builds: reload when the UI's files change
                const now = await (await fetch('stamp', { cache: 'no-store' })).text();
                stamp ??= now;
                if (now !== stamp) location.reload();
            }
        } catch { /* the plugin or the preview server is gone for the moment */ }
        setTimeout(poll, 33);
    }

    window.hafen = {
        info: () => info,
        // A listener added later hears the current values too.
        onChange(listener) { listeners.push(listener); shown.forEach((value, id) => listener(id, value)); },
        begin(id) { held.add(id); call('begin', id); },
        set(id, value) {
            call('set', id, value);
            if (shown.get(id) === value) return; // also ends a listener that sets what it hears
            shown.set(id, value);
            for (const listener of listeners) listener(id, value); // another control of the same parameter
        },
        note: (key, velocity = 0.8) => { call('note', key, velocity); },
        onLevel: listener => { levels.push(listener); },
        onDisplay: listener => { displays.push(listener); },
        onCode: listener => { codeListeners.push(listener); },
        async load(wasm, params) {
            loading = true;
            code ??= (await info).code; // before the load, or it could not be told apart
            const result = await call('load', 0, 0, `${base64(new Uint8Array(wasm))} ${utf8(describe(params))}`);
            if (result.ok) {
                const now = (await call('state')).code;
                if (now !== code) { code = now; codeChanged(); }
            }
            loading = false;
            return result;
        },
        // Sound for code that takes it: a Float32Array per channel, at most two. The plugin keeps
        // it in the DAW project. No channels: it forgets the one it has.
        async loadSample(channels, sampleRate, name = '') {
            const count = Math.min(2, channels.length), frames = channels[0]?.length ?? 0;
            if (!count) return { ...await call('sample-clear'), capacity: 0, frames: 0 };
            const { capacity } = await call('sample-begin', count, frames, `${sampleRate} ${utf8(name)}`);
            if (!capacity || !frames) return { ok: false, capacity: capacity ?? 0, frames: 0 };
            const kept = Math.min(frames, capacity), step = 0x40000;
            for (const channel of channels.slice(0, count))
                for (let at = 0; at < kept; at += step) {
                    const part = channel.slice(at, Math.min(at + step, kept));
                    await call('sample-data', 0, 0, base64(new Uint8Array(part.buffer)));
                }
            return { ...await call('sample-end'), capacity, frames: kept };
        },
        // How many frames of sound the code takes, per channel; 0: none.
        sampleCapacity: async () => (await call('sample-capacity')).capacity ?? 0,
        // The sound the plugin holds, or null: { name, sampleRate, frames, channels }, the channels
        // as Float32Arrays. Without `data` only how many there are.
        async sample({ data = true } = {}) {
            const { channels, frames, sampleRate, name } = await call('sample-info');
            if (!frames) return null;
            const info = { name, sampleRate, frames, channels };
            if (!data) return info;
            info.channels = [];
            for (let channel = 0; channel < channels; channel++) {
                const sound = new Float32Array(frames);
                for (let at = 0; at < frames;) {
                    const bytes = Uint8Array.from(atob((await call('sample-read', channel, at)).data), c => c.charCodeAt(0));
                    if (!bytes.length) return null; // it was replaced meanwhile
                    sound.set(new Float32Array(bytes.buffer), at);
                    at += bytes.length >> 2;
                }
                info.channels.push(sound);
            }
            return info;
        },
        // Plugins with a pool are apps: they keep settings, save files and open links.
        store: {
            async get(key) {
                const { value } = await call('store-get', 0, 0, utf8(key));
                return value === null || value === undefined ? null
                    : new TextDecoder().decode(Uint8Array.from(atob(value), c => c.charCodeAt(0)));
            },
            set: (key, value) => call('store-set', 0, 0, `${utf8(key)} ${utf8(value ?? '')}`),
        },
        // `data` is text or bytes. With `ask` the system's save dialog says where, and the answer is
        // { ok, path } or { ok: false, cancelled: true }; without, it goes into Documents.
        async saveFile(name, data, { ask = false } = {}) {
            const body = typeof data === 'string' ? utf8(data) : base64(new Uint8Array(data));
            if (!ask) return call('file-save', 0, 0, `${utf8(name)} ${body}`);
            const started = await call('file-save-as', 0, 0, `${utf8(name)} ${body}`);
            if (started.job === undefined) return { ok: false };
            for (;;) {
                await new Promise(resolve => setTimeout(resolve, 200));
                const { done, ...answer } = await call('file-save-result', 0, 0, String(started.job));
                if (done) return answer;
            }
        },
        openURL: url => call('open-url', 0, 0, url),
        compilers: async () => (await call('compilers')).languages ?? [],
        // `files` is { name: source text }. The answer comes when the compiler is done.
        async compile(language, files) {
            const parts = Object.entries(files).map(([name, text]) => `${utf8(name)} ${utf8(text)}`);
            const { job, error } = await call('compile', 0, 0, [language, ...parts].join(' '));
            if (job === undefined) return { ok: false, log: error ?? 'Compiling works only in the plugin.' };
            for (;;) {
                await new Promise(resolve => setTimeout(resolve, 200));
                const { done, ok, log, wasm } = await call('compile-result', 0, 0, String(job));
                if (!done) continue;
                const bytes = text => Uint8Array.from(atob(text), c => c.charCodeAt(0));
                return { ok, log: new TextDecoder().decode(bytes(log)), wasm: ok ? bytes(wasm) : undefined };
            }
        },
        // A locked copy of this plugin with a name of its own (core/host/product.h).
        // With `ask` the system's save dialog says where the folder with the copies goes. `notary`
        // is a notarytool keychain profile (macOS): Apple checks the copies, which takes minutes.
        async exportProduct({ name, vendor = '', document, ask = false, notary = '', formats = [] }) {
            const words = [name, vendor, document, notary].map(utf8).concat(ask ? '1' : '0', formats.join(','));
            const { job, error } = await call('export', 0, 0, words.join(' '));
            if (job === undefined) return { ok: false, message: error ?? 'Exporting works only in the plugin.' };
            for (;;) {
                await new Promise(resolve => setTimeout(resolve, 200));
                const { done, ok, message } = await call('export-result', job);
                if (done) return { ok, message };
            }
        },
        // The DAW's own menu for a parameter ("Create automation clip", ...), asked for at x, y of
        // the window. { shown: true } if the DAW shows it itself; else { items } for the page to
        // show ({ label, action, enabled, checked }, { separator: true }, { group, end }), none if
        // the DAW offers no menu. hostMenuPick runs an item.
        async hostMenu(id, x = 0, y = 0) {
            const scale = /Mac/.test(navigator.platform) ? 1 : window.devicePixelRatio || 1;
            const answer = await call('menu', id, 0, `${Math.round(x * scale)} ${Math.round(y * scale)}`);
            return { shown: !!answer.shown, items: answer.items ?? [] };
        },
        hostMenuPick: (id, action) => call('menu-pick', id, action),
        keepAlive: (yes = true) => call('keep-alive', yes ? 1 : 0),
        document: async () => (await call('document')).document,
        setDocument: text => call('document-set', 0, 0, utf8(text)),
        end(id) { held.delete(id); call('end', id); },
        presets: () => call('presets'),
        loadPreset: (name, user = false) => call('preset-load', user ? 1 : 0, 0, name),
        savePreset: name => call('preset-save', 1, 0, name),
        deletePreset: name => call('preset-delete', 1, 0, name),
    };
    poll();
})();
