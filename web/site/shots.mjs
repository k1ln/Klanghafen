// The screenshots of the website, into docs/img. Run after `python3 tools/site.py`:
//
//     node web/site/shots.mjs          (needs Chrome, and Node 22 or newer)
//
// It serves the tutorial plugins with the editor's own server (tools/preview.py) and takes the
// pictures in a headless Chrome, with the plugin playing.
import { spawn, spawnSync } from 'node:child_process';
import { cpSync, existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '../..');
const out = join(root, 'docs/img');
const temp = mkdtempSync(join(tmpdir(), 'hafen-shots-'));
const chrome = process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const python = process.platform === 'win32' ? 'python' : 'python3';
const running = [];
const sleep = ms => new Promise(done => setTimeout(done, ms));

// The editor's server for one plugin folder. `log`: a failed build to show.
async function serve(folder, wasm, log) {
    const script = `
import sys, time, pathlib
sys.path.insert(0, ${JSON.stringify(join(root, 'tools'))})
import preview
folder = pathlib.Path(sys.argv[1]).resolve()
build = preview.Build(folder)
if len(sys.argv) > 3:
    build.done(False, pathlib.Path(sys.argv[3]).read_text())
print(preview.serve(folder, pathlib.Path(sys.argv[2]), 0, build), flush=True)
time.sleep(600)
`;
    const child = spawn(python, ['-c', script, folder, wasm, ...(log ? [log] : [])]);
    running.push(child);
    return new Promise((done, fail) => {
        child.stdout.once('data', data => done(String(data).trim()));
        child.stderr.on('data', data => process.stderr.write(data));
        child.once('exit', code => fail(new Error(`the server ended with ${code}`)));
    });
}

async function browser() {
    const profile = join(temp, 'profile');
    const child = spawn(chrome, ['--headless=new', '--remote-debugging-port=0', `--user-data-dir=${profile}`,
        '--autoplay-policy=no-user-gesture-required', '--hide-scrollbars', '--mute-audio',
        '--no-first-run', 'about:blank'], { stdio: 'ignore' });
    running.push(child);
    const portFile = join(profile, 'DevToolsActivePort');
    for (let i = 0; i < 100 && !existsSync(portFile); i++) await sleep(100);
    const port = readFileSync(portFile, 'utf8').split('\n')[0];
    const pages = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
    const socket = new WebSocket(pages.find(p => p.type === 'page').webSocketDebuggerUrl);
    await new Promise(done => socket.addEventListener('open', done, { once: true }));
    const waiting = new Map();
    let calls = 0;
    socket.addEventListener('message', ({ data }) => {
        const message = JSON.parse(data);
        waiting.get(message.id)?.(message);
        if (message.method === 'Runtime.exceptionThrown')
            console.error('page:', message.params.exceptionDetails.exception?.description);
    });
    const send = (method, params = {}) => new Promise((done, fail) => {
        const id = ++calls;
        waiting.set(id, m => m.error ? fail(new Error(`${method}: ${m.error.message}`)) : done(m.result));
        socket.send(JSON.stringify({ id, method, params }));
    });
    await send('Runtime.enable');
    await send('Page.enable');
    return {
        async open(url, width, height, scale) {
            await send('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: scale, mobile: false });
            await send('Page.navigate', { url });
            await sleep(1500);
        },
        async run(expression) {
            const r = await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true, userGesture: true });
            if (r.exceptionDetails) throw new Error(r.exceptionDetails.exception?.description);
            return r.result.value;
        },
        // Holds keys down, as a player would: the editor plays them.
        async hold(keys) {
            await this.run('document.activeElement?.blur()');
            for (const key of keys)
                await send('Input.dispatchKeyEvent', { type: 'keyDown', key, text: key, code: `Key${key.toUpperCase()}` });
        },
        async shot(name, clip) {
            const { data } = await send('Page.captureScreenshot', { format: 'webp', quality: 90,
                ...(clip ? { clip: { ...clip, scale: 1 }, captureBeyondViewport: true } : {}) });
            const file = join(out, `${name}.webp`);
            writeFileSync(file, Buffer.from(data, 'base64'));
            console.log(`${name}.webp`, Math.round(data.length * 0.75 / 1024), 'kB');
        },
        // The plugin's window alone.
        async window(name) {
            const box = await this.run(`(() => { const r = document.getElementById('ui').getBoundingClientRect();
                return { x: r.x + scrollX + 1, y: r.y + scrollY + 1, width: r.width - 2, height: r.height - 2 }; })()`);
            await this.shot(name, box);
        },
    };
}

const tutorial = name => join(root, 'web/site/tutorial', name);
const wasm = name => join(root, 'docs/demo', name, 'dsp.wasm');
// A copy of a tutorial plugin, to change.
function copy(name, as) {
    const folder = join(temp, as);
    cpSync(tutorial(name), folder, { recursive: true,
        filter: path => !path.endsWith('target') && !path.endsWith('Cargo.lock') });
    return folder;
}
const start = page => page.run(`document.getElementById('start').click()`);
const input = (page, source, level) => page.run(`(() => {
    const set = (id, value, event) => { const e = document.getElementById(id); e.value = value;
        e.dispatchEvent(new Event(event, { bubbles: true })); };
    set('source', '${source}', 'change'); set('level', ${level}, 'input'); })()`);

try {
    mkdirSync(join(out, 'themes'), { recursive: true });
    const page = await browser();

    // The editor, with the synth playing a chord.
    await page.open(await serve(tutorial('lantern'), wasm('lantern')), 1440, 960, 1.5);
    await start(page);
    await sleep(800);
    await page.hold(['a', 'd', 'g']);
    await sleep(900);
    await page.shot('editor');
    await page.window('window-lantern');

    // A build error, marked in the code. The log is what the compiler really says.
    const broken = copy('tide', 'tide');
    const source = join(broken, 'gain.c');
    writeFileSync(source, readFileSync(source, 'utf8').replace('0.005f', '0.005f * detph'));
    const check = spawnSync(python, [join(root, 'hafen'), 'check', broken, '--json'], { encoding: 'utf8' });
    const target = `wasm_${JSON.parse(check.stdout.slice(check.stdout.indexOf('{'))).plugin}`;
    const log = join(temp, 'build.log');
    // hafen check sums the errors up; the editor gets the compiler's own words, as hafen dev does.
    const build = spawnSync('cmake', ['--build', join(root, 'build-check'), '--target', target], { encoding: 'utf8' });
    writeFileSync(log, build.stdout + build.stderr);
    await page.open(await serve(broken, wasm('tide'), log), 1440, 860, 1.5);
    await page.run(`(() => { const s = document.getElementById('file'); s.value = 'gain.c';
        s.dispatchEvent(new Event('change')); })()`);
    await start(page); // the previous version keeps playing
    await sleep(800);
    // The list of problems took room from the code: fit it again and bring the marked line into view.
    await page.run(`(() => { const editor = ace.edit(document.getElementById('code'));
        editor.resize(true); editor.scrollToLine(45, true, false); })()`);
    await sleep(800);
    await page.shot('editor-error');

    // The other two windows.
    await page.open(await serve(tutorial('tide'), wasm('tide')), 1200, 900, 2);
    await start(page);
    await sleep(1400);
    await page.window('window-tide');

    await page.open(await serve(tutorial('harbour'), wasm('harbour')), 1200, 900, 2);
    await start(page);
    await input(page, 'clicks', 0.8);
    await sleep(2600);
    await page.window('window-harbour');

    // The window a plugin has without a page of its own.
    const plain = copy('lantern', 'plain');
    rmSync(join(plain, 'ui'), { recursive: true });
    await page.open(await serve(plain, wasm('lantern')), 1200, 900, 2);
    await sleep(800);
    await page.window('default-window');

    // The colour schemes, on one small page.
    const themed = copy('lantern', 'themed');
    writeFileSync(join(themed, 'ui/index.html'), `<!DOCTYPE html><meta charset="utf-8">
<link rel="stylesheet" href="kit.css"><link rel="stylesheet" href="themes.css"><script src="hafen.js"></script><script src="kit.js"></script>
<body><header><h-name></h-name><h-presets></h-presets></header>
<h-panel name="Filter"><h-row><h-knob param="Cutoff" log></h-knob><h-knob param="Resonance"></h-knob>
<h-knob param="Sweep"></h-knob><h-knob param="Chorus"></h-knob></h-row></h-panel>
<h-slider param="Level"></h-slider><h-meter></h-meter></body>`);
    const plugin = JSON.parse(readFileSync(join(themed, 'plugin.json'), 'utf8'));
    plugin.window = [440, 300];
    writeFileSync(join(themed, 'plugin.json'), JSON.stringify(plugin));
    await page.open(await serve(themed, wasm('lantern')), 1200, 900, 2);
    for (const theme of ['default', 'neon-cyberpunk', 'bauhaus', 'vintage-analog', 'glassmorphism', 'terminal-phosphor']) {
        await page.run(`document.getElementById('ui').contentDocument.body.className = '${theme}'`);
        await sleep(400);
        await page.window(`themes/${theme}`);
    }
} finally {
    running.forEach(child => child.kill());
    await sleep(500);
    rmSync(temp, { recursive: true, force: true, maxRetries: 5 });
}
process.exit(0);
