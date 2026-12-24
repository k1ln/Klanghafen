// window.vstai, as VibePlugin's pages know it, on top of hafen.js. For plugins made by
// `hafen import`: their page stays as it was.
(() => {
    const values = new Map(), listeners = [], displays = [], touched = new Set(), keys = new Set();
    let started = false, pressing = false;

    // Such a page sends its own defaults while it starts. Until the user touches it, the DAW's
    // values stay.
    for (const type of ['pointerdown', 'keydown', 'wheel'])
        addEventListener(type, () => { started = true; }, { capture: true, passive: true });
    addEventListener('pointerdown', () => { pressing = true; }, true);

    // A drag is one gesture for the DAW, and no key may hang.
    function release() {
        pressing = false;
        for (const index of touched) hafen.end(index);
        touched.clear();
    }
    function allNotesOff() {
        keys.forEach(key => hafen.note(key, 0));
        keys.clear();
    }
    addEventListener('pointerup', () => { release(); allNotesOff(); }, true);
    addEventListener('pointercancel', () => { release(); allNotesOff(); }, true);
    addEventListener('blur', () => { release(); allNotesOff(); });

    const tell = (listener, value, index) => { try { listener(index, value); } catch (error) { console.error(error); } };
    hafen.onChange((index, value) => {
        if (values.get(index) === value) return; // what the page set itself
        values.set(index, value);
        listeners.forEach(listener => tell(listener, value, index));
    });
    hafen.onDisplay(numbers => displays.forEach(listener => { try { listener(numbers); } catch (error) { console.error(error); } }));

    window.vstai = {
        setParam(index, value) {
            index |= 0;
            value = +value;
            if (!started) return;
            if (pressing && !touched.has(index)) { touched.add(index); hafen.begin(index); }
            values.set(index, value);
            hafen.set(index, value);
        },
        getParam: index => values.get(index | 0) ?? 0,
        onParam(listener) {
            listeners.push(listener);
            setTimeout(() => values.forEach((value, index) => tell(listener, value, index)), 0);
        },
        onReady: listener => listener(),
        onDisplay: listener => { displays.push(listener); },
        noteOn(key, velocity = 1) { keys.add(key | 0); hafen.note(key | 0, velocity || 1); },
        noteOff(key) { keys.delete(key | 0); hafen.note(key | 0, 0); },
        hostMenu() {},
    };

    // Factory and saved presets, in a small list at the top.
    addEventListener('DOMContentLoaded', async () => {
        const { factory, user } = await hafen.presets();
        if (!factory.length && !user.length) return;
        const list = document.createElement('select');
        list.style.cssText = 'position:fixed;top:4px;right:4px;z-index:99999;max-width:180px;font:11px system-ui,sans-serif';
        list.add(new Option('Presets', ''));
        factory.forEach(name => list.add(new Option(name, 'f' + name)));
        user.forEach(name => list.add(new Option(name, 'u' + name)));
        list.onchange = () => {
            if (list.value) hafen.loadPreset(list.value.slice(1), list.value[0] === 'u');
        };
        document.body.append(list);
    });
})();
