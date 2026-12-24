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
