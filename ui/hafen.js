// The page's connection to the plugin, the same file in the DAW and in the browser preview.
//
//   await hafen.info()              { name, instrument, params } from plugin.json
//   hafen.set(id, value)            change the parameter with this id
//   hafen.begin(id), hafen.end(id)  around a drag, so the DAW records one gesture
//   hafen.onChange((id, value) => ...)  called at the start and when the DAW changes a value
(() => {
    const inPreview = window.parent !== window; // the browser preview shows the UI in a frame
    const waiting = new Map();
    let calls = 0;

    if (inPreview)
        window.addEventListener('message', ({ source, data }) => {
            if (source !== window.parent || !data?.hafenReply) return;
            waiting.get(data.hafenReply.id)?.(data.hafenReply.result);
            waiting.delete(data.hafenReply.id);
        });

    // In the DAW the plugin adds window.hafenCall, which can be just after this script runs.
    const ready = new Promise(resolve => (function check() {
        if (inPreview || window.hafenCall) resolve();
        else setTimeout(check, 10);
    })());

    async function call(op, param = 0, value = 0) {
        await ready;
        if (!inPreview) return window.hafenCall(op, param, value);
        return new Promise(resolve => {
            const id = ++calls;
            waiting.set(id, resolve);
            window.parent.postMessage({ hafen: { id, op, param, value } }, location.origin);
        });
    }

    const listeners = [], shown = new Map(), held = new Set();
    const info = call('params');
    let stamp, polls = 0;

    async function poll() {
        try {
            const { params } = await info;
            const { values } = await call('state'); // in the order of params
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
        set(id, value) { shown.set(id, value); call('set', id, value); },
        end(id) { held.delete(id); call('end', id); },
    };
    poll();
})();
