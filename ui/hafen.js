// The page's connection to the plugin, the same file in the DAW and in the browser preview.
//
//   hafen.set(index, value)            change a parameter
//   hafen.begin(index), hafen.end(index)   around a drag, so the DAW records one gesture
//   hafen.onChange((index, value) => ...)  called at the start and when the DAW changes a value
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

    async function call(op, index = 0, value = 0) {
        await ready;
        if (!inPreview) return window.hafenCall(op, index, value);
        return new Promise(resolve => {
            const id = ++calls;
            waiting.set(id, resolve);
            window.parent.postMessage({ hafen: { id, op, index, value } }, location.origin);
        });
    }

    const listeners = [], shown = [], held = new Set();
    let stamp, polls = 0;

    async function poll() {
        try {
            const { values } = await call('state');
            values.forEach((value, index) => {
                if (value === shown[index] || held.has(index)) return;
                shown[index] = value;
                for (const listener of listeners) listener(index, value);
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
        onChange(listener) { listeners.push(listener); },
        begin(index) { held.add(index); call('begin', index); },
        set(index, value) { shown[index] = value; call('set', index, value); },
        end(index) { held.delete(index); call('end', index); },
    };
    poll();
})();
