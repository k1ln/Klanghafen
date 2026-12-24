// Ready controls for a plugin window, as HTML elements. Put them into your plugin's ui/index.html:
//
//   <link rel="stylesheet" href="kit.css">
//   <script src="hafen.js"></script>
//   <script src="kit.js"></script>
//   <h-knob param="Cutoff"></h-knob>
//
// param is a parameter's name (or id) from plugin.json. The elements keep themselves in step with
// the plugin; no script of your own is needed. docs/ui.md lists them all.
(() => {
    const SVG = 'http://www.w3.org/2000/svg';
    const make = (tag, attributes = {}, ...children) => {
        const element = tag.startsWith('svg:') ? document.createElementNS(SVG, tag.slice(4)) : document.createElement(tag);
        for (const [name, value] of Object.entries(attributes)) element.setAttribute(name, value);
        element.append(...children);
        return element;
    };
    const clamp = x => Math.min(Math.max(x, 0), 1);

    // One parameter: its value, and its place 0..1 on a control. Frequencies are spread so that
    // every octave gets the same room ("log" asks for that, or forbids it with log="false").
    function parameter(p, element) {
        const wanted = element?.getAttribute('log');
        const log = p.min > 0 && (wanted !== null && wanted !== undefined ? wanted !== 'false' : p.unit === 'Hz' && p.max / p.min >= 50);
        const stepped = Boolean(p.steps || p.labels);
        const self = {
            ...p,
            value: p.default,
            stepped,
            position: (value = self.value) => clamp(log ? Math.log(value / p.min) / Math.log(p.max / p.min) : (value - p.min) / (p.max - p.min)),
            at(position) {
                const value = log ? p.min * (p.max / p.min) ** clamp(position) : p.min + (p.max - p.min) * clamp(position);
                return stepped ? Math.round(value) : value;
            },
            text(value = self.value) {
                if (p.labels) return p.labels[Math.round(value)] ?? '';
                if (p.unit === 'Hz' && value >= 1000) return `${(value / 1000).toFixed(value >= 10000 ? 1 : 2)} kHz`;
                const range = p.max - p.min, digits = p.steps || range >= 100 ? 0 : range >= 10 ? 1 : 2;
                return `${value.toFixed(digits)}${p.unit ? ` ${p.unit}` : ''}`;
            },
            // What a user typed, in the parameter's unit ("1.5k" is 1500), or null.
            read(text) {
                const label = p.labels?.findIndex(l => l.toLowerCase() === text.trim().toLowerCase());
                if (label >= 0) return label;
                const match = text.trim().replace(',', '.').match(/^(-?\d*\.?\d+)\s*(k)?/i);
                if (!match) return null;
                return Math.min(Math.max(Number(match[1]) * (match[2] ? 1000 : 1), p.min), p.max);
            },
            set(value) { self.value = value; hafen.set(p.id, value); },
            begin: () => hafen.begin(p.id),
            end: () => hafen.end(p.id),
            once(value) { self.begin(); self.set(value); self.end(); }, // a click: one gesture
        };
        return self;
    }

    // The parameter an attribute names, shown by `show` whenever it changes. null: there is none,
    // and the element says so.
    async function bind(element, attribute, show) {
        const { params } = await hafen.info();
        const wanted = element.getAttribute(attribute)?.trim() ?? '';
        const p = params.find(p => p.name.toLowerCase() === wanted.toLowerCase())
            ?? params.find(p => String(p.id) === wanted);
        if (!p) {
            element.replaceChildren(make('span', { class: 'h-missing' }, `no parameter "${wanted}"`));
            console.error(`<${element.localName} ${attribute}="${wanted}">: plugin.json has no such parameter. It has: ${params.map(p => p.name).join(', ')}`);
            return null;
        }
        const one = parameter(p, element);
        hafen.onChange((id, value) => {
            if (id !== p.id) return;
            one.value = value;
            show(value);
        });
        return one;
    }

    // Dragging on an element: move(event, start) from pointerdown to release.
    function drag(element, down, move, up) {
        element.addEventListener('pointerdown', event => {
            if (event.button !== 0) return;
            event.preventDefault();
            element.setPointerCapture(event.pointerId);
            element.focus?.();
            if (down(event) === false) return;
            const moved = e => move(e);
            const done = () => {
                element.removeEventListener('pointermove', moved);
                element.removeEventListener('pointerup', done);
                element.removeEventListener('pointercancel', done);
                up();
            };
            element.addEventListener('pointermove', moved);
            element.addEventListener('pointerup', done);
            element.addEventListener('pointercancel', done);
        });
    }

    class Element extends HTMLElement {
        connectedCallback() {
            if (this.built) return;
            this.built = true;
            this.build();
        }
    }

    // ---- knob and slider: drag, wheel, arrow keys, double click back to the default, and the
    // value can be typed (double click on it).
    class Dragged extends Element {
        async build() {
            let shown = () => {};
            const p = await bind(this, 'param', value => shown(value));
            if (!p) return;
            const name = this.getAttribute('label') ?? p.name;
            const { control, draw, along } = this.control(p);
            const value = make('span', { class: 'h-value', title: 'double click to type' });
            for (const [key, text] of Object.entries({ tabindex: 0, role: 'slider', 'aria-label': name, 'aria-valuemin': p.min, 'aria-valuemax': p.max }))
                control.setAttribute(key, text);
            this.replaceChildren(make('span', { class: 'h-label' }, name), control, value);
            shown = current => {
                draw(p.position(current));
                value.textContent = p.text(current);
                control.setAttribute('aria-valuenow', current);
                control.setAttribute('aria-valuetext', p.text(current));
            };
            shown(p.value);
            const change = next => { p.set(next); shown(next); };
            const once = next => { p.once(next); shown(next); };
            const step = direction => once(p.stepped
                ? Math.min(Math.max(Math.round(p.value) + direction, p.min), p.max)
                : p.at(p.position() + direction / 100));

            let position, x, y;
            drag(control, e => { p.begin(); ({ clientX: x, clientY: y } = e); position = p.position(); }, e => {
                const travel = along ? along(e.clientX - x, e.clientY - y) : (e.clientX - x + y - e.clientY) / 200;
                position = clamp(position + travel * (e.shiftKey ? .2 : 1)); // shift: finely
                ({ clientX: x, clientY: y } = e);
                change(p.at(position));
            }, () => p.end());
            control.addEventListener('dblclick', () => once(p.default));
            control.addEventListener('wheel', e => { e.preventDefault(); if (e.deltaY) step(e.deltaY < 0 ? 1 : -1); }, { passive: false });
            control.addEventListener('keydown', e => {
                const direction = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1 }[e.key];
                if (direction) step(direction);
                else if (e.key === 'Home') once(p.min);
                else if (e.key === 'End') once(p.max);
                else return;
                e.preventDefault();
            });
            value.addEventListener('dblclick', () => {
                const field = make('input', { class: 'h-value', 'aria-label': name });
                field.value = p.text().replace(/ .*/, '') + (p.text().includes('kHz') ? 'k' : '');
                const close = keep => {
                    const typed = keep ? p.read(field.value) : null;
                    field.onblur = null;
                    field.replaceWith(value);
                    if (typed !== null) once(p.stepped ? Math.round(typed) : typed);
                };
                field.onblur = () => close(true);
                field.onkeydown = e => { if (e.key === 'Enter') close(true); if (e.key === 'Escape') close(false); };
                value.replaceWith(field);
                field.focus();
                field.select();
            });
        }
    }

    class Knob extends Dragged {
        control() {
            const point = (position, radius) => {
                const angle = (position * 270 - 135) * Math.PI / 180;
                return [24 + radius * Math.sin(angle), 24 - radius * Math.cos(angle)];
            };
            const arc = position => {
                const [x0, y0] = point(0, 20), [x1, y1] = point(position, 20);
                return `M${x0} ${y0}A20 20 0 ${position * 270 > 180 ? 1 : 0} 1 ${x1} ${y1}`;
            };
            const filled = make('svg:path', { class: 'arc' }), indicator = make('svg:line', { class: 'ind' });
            const control = make('svg:svg', { class: 'h-knob', viewBox: '0 0 48 48' },
                make('svg:circle', { class: 'face', cx: 24, cy: 24, r: 15 }),
                make('svg:path', { class: 'track', d: arc(1) }), filled, indicator);
            const draw = position => {
                filled.setAttribute('d', arc(Math.max(position, .001)));
                const [x1, y1] = point(position, 6), [x2, y2] = point(position, 14);
                for (const [key, v] of Object.entries({ x1, y1, x2, y2 })) indicator.setAttribute(key, v);
            };
            return { control, draw };
        }
    }

    class Slider extends Dragged {
        control() {
            const fill = make('i'), control = make('div', { class: 'h-fader' }, fill);
            const vertical = this.hasAttribute('vertical');
            return {
                control,
                draw: position => fill.style[vertical ? 'height' : 'width'] = `${position * 100}%`,
                along: (dx, dy) => vertical ? -dy / control.clientHeight : dx / control.clientWidth,
            };
        }
    }

    // ---- choices
    class Toggle extends Element { // on is the parameter's highest value
        async build() {
            const button = make('button', { type: 'button', 'aria-pressed': 'false' });
            let p;
            const show = value => {
                const on = value > (p.min + p.max) / 2;
                button.setAttribute('aria-pressed', on);
                button.textContent = p.labels?.[on ? p.max : p.min] ?? (on ? 'On' : 'Off');
            };
            p = await bind(this, 'param', value => p && show(value));
            if (!p) return;
            const name = this.getAttribute('label') ?? p.name;
            button.setAttribute('aria-label', name);
            button.onclick = () => { const next = p.value > (p.min + p.max) / 2 ? p.min : p.max; p.once(next); show(next); };
            this.replaceChildren(make('span', { class: 'h-label' }, name), button);
            show(p.value);
        }
    }

    // A parameter with "labels": buttons side by side (h-choice) or a list (h-select).
    class Choice extends Element {
        async build() {
            let show = () => {};
            const p = await bind(this, 'param', value => show(value));
            if (!p) return;
            const name = this.getAttribute('label') ?? p.name;
            const labels = p.labels ?? Array.from({ length: p.max - p.min + 1 }, (_, i) => String(p.min + i));
            const group = make('div', { class: 'h-segments', role: 'group', 'aria-label': name });
            labels.forEach((label, i) => {
                const button = make('button', { type: 'button' }, label);
                button.onclick = () => { p.once(p.min + i); show(p.min + i); };
                group.append(button);
            });
            show = value => [...group.children].forEach((b, i) => b.setAttribute('aria-pressed', p.min + i === Math.round(value)));
            this.replaceChildren(make('span', { class: 'h-label' }, name), group);
            show(p.value);
        }
    }

    class Select extends Element {
        async build() {
            const list = make('select');
            let p;
            p = await bind(this, 'param', value => list.value = Math.round(value));
            if (!p) return;
            const name = this.getAttribute('label') ?? p.name;
            list.setAttribute('aria-label', name);
            const labels = p.labels ?? Array.from({ length: p.max - p.min + 1 }, (_, i) => String(p.min + i));
            list.append(...labels.map((label, i) => new Option(label, p.min + i)));
            list.value = Math.round(p.value);
            list.onchange = () => p.once(Number(list.value));
            this.replaceChildren(make('span', { class: 'h-label' }, name), list);
        }
    }

    class Stepper extends Element { // step="12" for octaves
        async build() {
            const value = make('span', { class: 'h-value' });
            let p;
            p = await bind(this, 'param', current => p && (value.textContent = p.text(current)));
            if (!p) return;
            const name = this.getAttribute('label') ?? p.name, step = Number(this.getAttribute('step') ?? 1);
            const button = (text, direction) => {
                const b = make('button', { type: 'button', 'aria-label': `${name} ${direction > 0 ? 'up' : 'down'}` }, text);
                b.onclick = () => {
                    const next = Math.min(Math.max(p.value + direction * step, p.min), p.max);
                    p.once(next);
                    value.textContent = p.text(next);
                };
                return b;
            };
            value.textContent = p.text();
            this.replaceChildren(make('span', { class: 'h-label' }, name), make('div', { class: 'h-steps' }, button('−', -1), value, button('+', 1)));
        }
    }

    // ---- two parameters on one pad: <h-xy x="Cutoff" y="Resonance">
    class XY extends Element {
        async build() {
            const dot = make('i'), pad = make('div', { class: 'h-pad' }, dot);
            let x, y;
            const show = () => {
                if (!x || !y) return;
                dot.style.left = `${x.position() * 100}%`;
                dot.style.top = `${(1 - y.position()) * 100}%`;
            };
            [x, y] = await Promise.all([bind(this, 'x', v => { if (x) x.value = v; show(); }),
                                        bind(this, 'y', v => { if (y) y.value = v; show(); })]);
            if (!x || !y) return;
            const to = e => {
                const box = pad.getBoundingClientRect();
                x.set(x.at((e.clientX - box.left) / box.width));
                y.set(y.at(1 - (e.clientY - box.top) / box.height));
                show();
            };
            drag(pad, e => { x.begin(); y.begin(); to(e); }, to, () => { x.end(); y.end(); });
            pad.addEventListener('dblclick', () => { x.once(x.default); y.once(y.default); show(); });
            this.replaceChildren(make('span', { class: 'h-label' }, this.getAttribute('label') ?? `${x.name} / ${y.name}`), pad);
            show();
        }
    }

    // ---- an envelope to drag: <h-adsr attack="Attack" decay="Decay" sustain="Sustain" release="Release">
    // Any of the four may be left out.
    class Adsr extends Element {
        async build() {
            const stages = {};
            let draw = () => {};
            await Promise.all(['attack', 'decay', 'sustain', 'release'].filter(name => this.hasAttribute(name)).map(async name => {
                const p = await bind(this, name, value => { if (stages[name]) stages[name].value = value; draw(); });
                if (p) stages[name] = p;
            }));
            if (this.querySelector('.h-missing')) return;
            const W = 200, H = 90, part = (W - 12) / 4, top = 8, floor = H - 6;
            const at = (name, otherwise) => stages[name] ? stages[name].position() : otherwise;
            const shape = make('svg:path'), svg = make('svg:svg', { class: 'h-adsr', viewBox: `0 0 ${W} ${H}` }, shape);
            const handles = [['attack', null], ['decay', 'sustain'], ['release', null]].map(([across, up]) => {
                const circle = make('svg:circle', { r: 5 });
                if (stages[across] || stages[up]) svg.append(circle);
                return { circle, across, up };
            });
            draw = () => {
                const ax = 6 + at('attack', 0) * part, dx = ax + at('decay', 0) * part;
                const sy = floor - at('sustain', .7) * (floor - top), sx = dx + part, rx = sx + at('release', 0) * part;
                shape.setAttribute('d', `M6 ${floor}L${ax} ${top}L${dx} ${sy}L${sx} ${sy}L${rx} ${floor}`);
                [[ax, top], [dx, sy], [rx, floor]].forEach(([x, y], i) => {
                    handles[i].circle.setAttribute('cx', x);
                    handles[i].circle.setAttribute('cy', y);
                });
            };
            for (const { circle, across, up } of handles) {
                const moving = [stages[across], stages[up]].filter(Boolean);
                let x, y, placeX, placeY;
                drag(circle, e => {
                    moving.forEach(p => p.begin());
                    ({ clientX: x, clientY: y } = e);
                    placeX = at(across, 0);
                    placeY = at(up, 0);
                }, e => {
                    const scale = W / svg.getBoundingClientRect().width;
                    if (stages[across]) stages[across].set(stages[across].at(placeX + (e.clientX - x) * scale / part));
                    if (stages[up]) stages[up].set(stages[up].at(placeY - (e.clientY - y) * scale / (floor - top)));
                    draw();
                }, () => moving.forEach(p => p.end()));
            }
            this.replaceChildren(make('span', { class: 'h-label' }, this.getAttribute('label') ?? 'Envelope'), svg);
            draw();
        }
    }

    // ---- one control per parameter: what the default window shows
    class Controls extends Element {
        async build() {
            const { params } = await hafen.info();
            this.append(...params.map(p => {
                const letters = (p.labels ?? []).join('').length;
                const tag = !p.labels ? 'h-knob' : p.labels.length === 2 && /^(off|no)$/i.test(p.labels[0]) ? 'h-toggle'
                    : letters <= 18 ? 'h-choice' : 'h-select';
                return make(tag, { param: p.id });
            }));
        }
    }

    class Name extends Element {
        async build() {
            const { name } = await hafen.info();
            document.title = this.textContent = name;
        }
    }

    // Factory presets come from plugin.json; "Yours" are saved by the window.
    class Presets extends Element {
        async build() {
            const list = make('select', { 'aria-label': 'Preset' }), field = make('input', { 'aria-label': 'Preset name', spellcheck: 'false' });
            const save = make('button', { type: 'button' }, 'Save'), remove = make('button', { type: 'button' }, 'Delete');
            field.value = 'My preset';
            const selected = () => ({ user: list.value[0] === 'u', name: list.value.slice(2) });
            const fill = ({ factory, user, canSave }, select = '') => {
                list.replaceChildren(new Option('Presets', ''));
                for (const [title, names, kind] of [['Factory', factory, 'f'], ['Yours', user, 'u']]) {
                    if (!names.length) continue;
                    const group = make('optgroup', { label: title });
                    group.append(...names.map(name => new Option(name, `${kind}:${name}`)));
                    list.append(group);
                }
                list.value = select;
                field.hidden = save.hidden = !canSave;
                remove.hidden = !select.startsWith('u:');
                this.hidden = !canSave && !factory.length;
            };
            list.onchange = async () => {
                remove.hidden = !selected().user;
                if (!list.value) return;
                const { user, name } = selected();
                if (user) field.value = name;
                await hafen.loadPreset(name, user);
            };
            save.onclick = async () => {
                const name = field.value.trim();
                const result = await hafen.savePreset(name);
                fill(result, result.ok ? `u:${name}` : '');
                field.classList.toggle('bad', !result.ok); // a name that cannot be a file
            };
            remove.onclick = async () => fill(await hafen.deletePreset(selected().name));
            this.hidden = true;
            this.append(list, field, save, remove);
            fill(await hafen.presets());
        }
    }

    // ---- the output's level, -60..0 dB. Hidden where the host gives none (LV2).
    class Meter extends Element {
        build() {
            const bars = [make('b'), make('b')], shown = [0, 0];
            this.append(...bars.map(bar => make('i', {}, bar)));
            this.hidden = true;
            hafen.onLevel(level => {
                this.hidden = false;
                bars.forEach((bar, c) => {
                    shown[c] = Math.max(level[c], shown[c] * .85); // falls slowly
                    bar.style.width = `${clamp(1 + 20 * Math.log10(shown[c] || 1e-6) / 60) * 100}%`;
                    bar.classList.toggle('over', shown[c] >= 1);
                });
            });
        }
    }

    // ---- keys for an instrument (hidden for an effect): mouse, touch, and the computer's keys
    // A to K, with Z and X for the octave. <h-keyboard octaves="2" start="48">
    class Keyboard extends Element {
        async build() {
            this.hidden = true;
            if (!(await hafen.info()).instrument) return;
            this.hidden = false;
            const octaves = Number(this.getAttribute('octaves') ?? 2), first = Number(this.getAttribute('start') ?? 48);
            const black = key => [1, 3, 6, 8, 10].includes(key % 12);
            const keys = new Map(), playing = new Map(); // MIDI key -> element; what holds it -> key
            const whites = Array.from({ length: octaves * 12 + 1 }, (_, i) => first + i).filter(k => !black(k));
            for (let key = first, white = 0; key <= first + octaves * 12; ++key) {
                const element = make('div', { class: black(key) ? 'black' : '', 'data-key': key });
                if (black(key)) {
                    element.style.left = `${(white - .3) / whites.length * 100}%`;
                    element.style.width = `${.6 / whites.length * 100}%`;
                } else ++white;
                keys.set(key, element);
                this.append(element);
            }
            const show = key => keys.get(key)?.classList.toggle('down', [...playing.values()].includes(key));
            const play = (holder, key) => {
                const before = playing.get(holder);
                if (before === key) return;
                if (before !== undefined) {
                    playing.delete(holder);
                    if (![...playing.values()].includes(before)) hafen.note(before, 0);
                    show(before);
                }
                if (key === undefined) return;
                if (![...playing.values()].includes(key)) hafen.note(key, .8);
                playing.set(holder, key);
                show(key);
            };
            const under = e => {
                const element = document.elementFromPoint(e.clientX, e.clientY);
                return element?.parentElement === this ? Number(element.dataset.key) : undefined;
            };
            this.addEventListener('pointerdown', e => {
                e.preventDefault();
                this.setPointerCapture(e.pointerId);
                play(e.pointerId, under(e));
            });
            this.addEventListener('pointermove', e => { if (playing.has(e.pointerId)) play(e.pointerId, under(e) ?? playing.get(e.pointerId)); });
            for (const type of ['pointerup', 'pointercancel']) this.addEventListener(type, e => play(e.pointerId, undefined));

            let octave = 0;
            const typed = e => e.ctrlKey || e.metaKey || e.altKey || e.target.matches?.('input, select, textarea');
            window.addEventListener('keydown', e => {
                if (typed(e) || e.repeat) return;
                const index = 'awsedftgyhujk'.indexOf(e.key.toLowerCase());
                if (e.key.toLowerCase() === 'z') octave = Math.max(octave - 1, -3);
                else if (e.key.toLowerCase() === 'x') octave = Math.min(octave + 1, 3);
                else if (index >= 0) play(e.code, Math.min(Math.max(first + 12 + 12 * octave + index, 0), 127));
            });
            window.addEventListener('keyup', e => play(e.code, undefined));
            // Nothing may hang when the window loses the keyboard or closes.
            const release = () => [...playing.keys()].forEach(holder => play(holder, undefined));
            window.addEventListener('blur', release);
            window.addEventListener('pagehide', release);
        }
    }

    for (const [tag, type] of Object.entries({
        'h-knob': Knob, 'h-slider': Slider, 'h-toggle': Toggle, 'h-choice': Choice, 'h-select': Select,
        'h-stepper': Stepper, 'h-xy': XY, 'h-adsr': Adsr, 'h-controls': Controls, 'h-name': Name,
        'h-presets': Presets, 'h-meter': Meter, 'h-keyboard': Keyboard,
    })) customElements.define(tag, type);
})();
