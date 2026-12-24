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
    const info = call('params');
    let stamp, polls = 0;

    async function poll() {
        try {
            const { params } = await info;
            const { values, level, display } = await call('state'); // values in the order of params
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
        end(id) { held.delete(id); call('end', id); },
        presets: () => call('presets'),
        loadPreset: (name, user = false) => call('preset-load', user ? 1 : 0, 0, name),
        savePreset: name => call('preset-save', 1, 0, name),
        deletePreset: name => call('preset-delete', 1, 0, name),
    };
    poll();
})();
