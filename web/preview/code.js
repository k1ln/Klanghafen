// The code view: the plugin's files, saved back through the server of "hafen dev", which then
// rebuilds. Ace (build/tools/ace, from tools/setup.py) colours the code; without it, plain text.
const $ = id => document.getElementById(id);
const MODES = { c: 'c_cpp', h: 'c_cpp', cpp: 'c_cpp', hpp: 'c_cpp', cc: 'c_cpp', dsp: 'c_cpp', lib: 'c_cpp',
                d: 'd', nim: 'nim', zig: 'zig', go: 'golang', rs: 'rust', ts: 'typescript', js: 'javascript',
                html: 'html', svg: 'html', css: 'css', json: 'json', toml: 'toml', md: 'markdown' };

const getJson = async url => {
    const response = await fetch(url, { cache: 'no-store' });
    if (!response.ok) throw new Error(response.statusText);
    return response.json();
};
const post = (url, body) => fetch(url, { method: 'POST', body, headers: { 'X-Hafen': '1' } });

// One editing widget with a document (text, undo, cursor) per file.
async function widget(changed, save) {
    const loaded = await new Promise(resolve => {
        const script = document.createElement('script');
        script.src = 'ace/ace.js';
        script.onload = () => resolve(true);
        script.onerror = () => resolve(false);
        document.head.append(script);
    });
    if (!loaded) {
        const area = document.createElement('textarea');
        area.spellcheck = false;
        $('code').append(area);
        let open = null;
        area.oninput = () => { open.text = area.value; changed(); };
        area.onkeydown = event => {
            if ((event.metaKey || event.ctrlKey) && event.key === 's') { event.preventDefault(); save(); }
        };
        return {
            create: text => ({ text }),
            show(document) { open = document; area.value = document.text; },
            text: document => document.text,
            replace(document, text) { document.text = text; if (document === open) area.value = text; },
            goto(line) {
                const lines = area.value.split('\n');
                const at = lines.slice(0, line - 1).join('\n').length + (line > 1);
                area.focus();
                area.setSelectionRange(at, at + (lines[line - 1]?.length ?? 0));
            },
            mark() {},
        };
    }
    ace.config.set('basePath', 'ace');
    const editor = ace.edit($('code'), { theme: 'ace/theme/tomorrow_night', fontSize: 13, useWorker: false });
    editor.commands.addCommand({ name: 'save', bindKey: { win: 'Ctrl-S', mac: 'Command-S' }, exec: save });
    return {
        create(text, name) {
            const mode = MODES[name.split('.').pop()] ?? 'text';
            const session = ace.createEditSession(text, `ace/mode/${mode}`);
            session.setUseWorker(false);
            session.on('change', changed);
            return session;
        },
        show(session) { editor.setSession(session); editor.focus(); },
        text: session => session.getValue(),
        replace(session, text) { if (session.getValue() !== text) session.setValue(text); },
        goto(line, column) { editor.gotoLine(line, column - 1, true); editor.focus(); },
        mark(session, problems) {
            session.setAnnotations(problems.map(p => (
                { row: p.line - 1, column: p.column - 1, text: p.message, type: p.warning ? 'warning' : 'error' })));
        },
    };
}

export async function codeView(plugin) {
    const documents = new Map(); // name -> { body, saved, stamp }
    let current = null, files = {}, problems = [];
    const view = await widget(() => update(), () => save());

    const dirty = doc => view.text(doc.body) !== doc.saved;

    function update() {
        const doc = documents.get(current);
        if (!doc) return;
        $('save').disabled = !dirty(doc);
        for (const option of $('file').options) {
            const other = documents.get(option.value);
            option.textContent = other && dirty(other) ? `${option.value} •` : option.value;
        }
    }

    async function read(name) {
        const { text, stamp } = await getJson(`file?path=${encodeURIComponent(name)}`);
        let doc = documents.get(name);
        if (!doc) documents.set(name, doc = { body: view.create(text, name), saved: text, stamp });
        else {
            Object.assign(doc, { saved: text, stamp });
            view.replace(doc.body, text);
        }
        return doc;
    }

    async function open(name, line, column = 1) {
        const doc = documents.get(name) ?? await read(name);
        current = name;
        $('file').value = name;
        $('fileNote').textContent = '';
        view.show(doc.body);
        view.mark(doc.body, problems.filter(p => p.file === name));
        if (line) view.goto(line, column);
        update();
    }

    async function save() {
        const name = current, doc = documents.get(name);
        if (!doc || !dirty(doc)) return;
        const text = view.text(doc.body);
        const url = `file?path=${encodeURIComponent(name)}`;
        let response = await post(`${url}&stamp=${doc.stamp}`, text);
        if (response.status === 409) { // another editor or an AI wrote it
            if (!confirm(`${name} has changed on disk since you opened it. Overwrite it with yours?`)) return;
            response = await post(url, text);
        }
        if (!response.ok) {
            $('fileNote').textContent = `Not saved: ${response.statusText}`;
            return;
        }
        Object.assign(doc, { saved: text, stamp: (await response.json()).stamp });
        $('fileNote').textContent = 'Saved.';
        update();
    }

    // Files change outside this page too: take the new text, unless there are unsaved changes here.
    async function refresh() {
        try {
            const listing = await getJson('files');
            const names = Object.keys(listing.files);
            if (names.join('\n') !== Object.keys(files).join('\n')) {
                $('file').replaceChildren(...names.map(name => new Option(name, name)));
                $('file').value = current;
            }
            files = listing.files;
            $('ownWindow').hidden = listing.ownWindow;
            for (const [name, doc] of documents) {
                if (!(name in files) || files[name] === doc.stamp) continue;
                if (!dirty(doc)) await read(name);
                else if (name === current) $('fileNote').textContent = 'Changed on disk too.';
            }
            update();
        } catch { /* the server is gone for the moment */ }
        setTimeout(refresh, 1000);
    }

    $('file').onchange = () => open($('file').value);
    $('save').onclick = save;
    $('ownWindow').onclick = async () => {
        await post('own-window');
        files = {};
        const { files: listed } = await getJson('files');
        $('file').replaceChildren(...Object.keys(listed).map(name => new Option(name, name)));
        $('ui').src = 'ui/index.html';
        await open('ui/index.html');
    };
    window.addEventListener('beforeunload', event => {
        if ([...documents.values()].some(dirty)) event.preventDefault();
    });

    const listing = await getJson('files');
    files = listing.files;
    const names = Object.keys(files);
    $('file').replaceChildren(...names.map(name => new Option(name, name)));
    const main = plugin().source;
    await open(names.includes(main) ? main : names.find(n => !n.endsWith('.json')) ?? names[0]);
    refresh();

    return {
        built(state) {
            problems = state.problems;
            for (const [name, doc] of documents) view.mark(doc.body, problems.filter(p => p.file === name));
            $('problems').hidden = !problems.length;
            $('problems').replaceChildren(...problems.map(p => {
                const item = document.createElement('li'), button = document.createElement('button');
                button.textContent = `${p.file}:${p.line}  ${p.message}`;
                button.onclick = () => open(p.file, p.line, p.column);
                item.append(button);
                return item;
            }));
            $('logBox').hidden = state.ok;
            $('log').textContent = state.log;
        },
    };
}
