// Klanghafen in VS Code. It runs "./hafen dev" for one plugin and shows the page that command
// serves, without its code view: the code is in VS Code. Build errors go to the Problems panel.
// Everything that builds is in ./hafen, so the terminal and the browser can do the same.
const vscode = require('vscode');
const childProcess = require('child_process');
const fs = require('fs');
const http = require('http');
const net = require('net');
const path = require('path');

const windows = process.platform === 'win32';
let session = null; // the plugin that runs: { folder, process, port, panel, timer }
let output, problems, status;

// The open folder that is Klanghafen.
function root() {
    const found = vscode.workspace.workspaceFolders?.map(f => f.uri.fsPath)
        .find(folder => fs.existsSync(path.join(folder, 'hafen')) && fs.existsSync(path.join(folder, 'tools')));
    if (!found) vscode.window.showErrorMessage('Klanghafen: open the Klanghafen folder first.');
    return found;
}

const hafen = (home, args, options) =>
    childProcess.spawn(windows ? 'python' : 'python3', [path.join(home, 'hafen'), ...args], { cwd: home, ...options });

function plugins(home) {
    return ['plugins', 'examples'].flatMap(group => {
        const folder = path.join(home, group);
        if (!fs.existsSync(folder)) return [];
        return fs.readdirSync(folder)
            .filter(name => fs.existsSync(path.join(folder, name, 'plugin.json')))
            .map(name => ({ label: name, description: group, folder: path.join(folder, name) }));
    });
}

// The plugin of the file in front comes first.
async function pick(home) {
    const current = vscode.window.activeTextEditor?.document.uri.fsPath ?? '';
    const items = plugins(home).sort((a, b) =>
        current.startsWith(b.folder + path.sep) - current.startsWith(a.folder + path.sep));
    const create = { label: '$(add) New plugin…' };
    const chosen = await vscode.window.showQuickPick([...items, create], { placeHolder: 'Which plugin?' });
    if (chosen === create) return newPlugin();
    return chosen?.folder;
}

const freePort = () => new Promise((resolve, reject) => {
    const server = net.createServer().listen(0, '127.0.0.1', () => {
        const { port } = server.address();
        server.close(() => resolve(port));
    });
    server.on('error', reject);
});

async function open(folder) {
    const home = root();
    if (!home) return;
    folder ??= await pick(home);
    if (!folder) return;
    stop();
    const port = await freePort();
    const name = path.basename(folder);
    // Its own process group, so that stopping also stops a build that is running.
    const child = hafen(home, ['dev', folder, '--port', String(port), '--stop-with-stdin'], { detached: !windows });
    const running = session = { folder, process: child, port };
    status.text = `$(sync~spin) Klanghafen: building ${name}`;
    status.show();
    output.clear();
    let said = '';
    const listen = data => {
        output.append(String(data));
        said = (said + data).slice(-4000);
        if (!running.panel && session === running && said.includes('editor and preview:')) show(running, name);
    };
    child.stdout.on('data', listen);
    child.stderr.on('data', listen);
    child.on('error', error => vscode.window.showErrorMessage(`Klanghafen: cannot run Python: ${error.message}`));
    child.on('exit', async code => {
        if (session !== running) return; // stopped on purpose
        stop();
        const why = said.match(/^hafen: .*$/gm)?.map(line => line.slice(7)).join('. ') ?? `exit code ${code}`;
        const answer = await vscode.window.showErrorMessage(`Klanghafen: ${name} stopped: ${why}`, 'Show output');
        if (answer) output.show();
    });
}

async function show(running, name) {
    const address = await vscode.env.asExternalUri(vscode.Uri.parse(`http://127.0.0.1:${running.port}/`));
    if (session !== running || running.panel) return;
    const url = `${address.toString().replace(/\/$/, '')}/?panel`;
    const panel = vscode.window.createWebviewPanel('klanghafen', `Klanghafen: ${name}`,
        { viewColumn: vscode.ViewColumn.Beside, preserveFocus: true },
        { enableScripts: true, retainContextWhenHidden: true }); // the sound goes on when hidden
    // The same page in a browser, where the microphone and a MIDI keyboard work.
    panel.webview.onDidReceiveMessage(() => vscode.env.openExternal(address));
    panel.webview.html = `<!DOCTYPE html>
<html lang="en">
<meta charset="utf-8">
<meta http-equiv="Content-Security-Policy"
      content="default-src 'none'; frame-src ${new URL(url).origin}; style-src 'unsafe-inline'; script-src 'nonce-hafen'">
<style>
  html, body { margin: 0; padding: 0; height: 100%; } body { display: flex; flex-direction: column; }
  iframe { border: 0; width: 100%; flex: 1; }
  button { align-self: flex-end; margin: 4px; border: 0; padding: 3px 10px; cursor: pointer;
           background: var(--vscode-button-secondaryBackground); color: var(--vscode-button-secondaryForeground); }
</style>
<button title="The same page, with your microphone and MIDI keyboard">Open in browser</button>
<iframe src="${url}" allow="autoplay"></iframe>
<script nonce="hafen">
  const vscode = acquireVsCodeApi();
  document.querySelector('button').onclick = () => vscode.postMessage('browser');
</script>
</html>`;
    panel.onDidDispose(() => { if (session === running) stop(); });
    running.panel = panel;
    status.text = `$(pulse) Klanghafen: ${name}`;
    watch(running);
}

// The last build's errors, from the same server.
function watch(running) {
    let seen = -1;
    const poll = () => {
        http.get({ host: '127.0.0.1', port: running.port, path: '/build' }, response => {
            let text = '';
            response.on('data', data => text += data);
            response.on('end', () => {
                try {
                    const build = JSON.parse(text);
                    if (build.n !== seen) {
                        seen = build.n;
                        report(running.folder, build);
                    }
                } catch { /* next time */ }
            });
        }).on('error', () => {});
        if (session === running) running.timer = setTimeout(poll, 500);
    };
    poll();
}

function report(folder, build) {
    problems.clear();
    const byFile = new Map();
    for (const p of build.problems) {
        const start = new vscode.Position(Math.max(p.line - 1, 0), Math.max(p.column - 1, 0));
        const diagnostic = new vscode.Diagnostic(new vscode.Range(start, start.translate(0, 200)), p.message,
            p.warning ? vscode.DiagnosticSeverity.Warning : vscode.DiagnosticSeverity.Error);
        diagnostic.source = 'hafen';
        byFile.set(p.file, [...byFile.get(p.file) ?? [], diagnostic]);
    }
    for (const [file, list] of byFile) problems.set(vscode.Uri.file(path.join(folder, file)), list);
    if (!build.ok) vscode.window.setStatusBarMessage('Klanghafen: build failed, see Problems', 5000);
}

function stop() {
    const running = session;
    if (!running) return;
    session = null;
    clearTimeout(running.timer);
    const { pid } = running.process;
    if (pid && running.process.exitCode === null) {
        try {
            if (windows) childProcess.spawnSync('taskkill', ['/pid', String(pid), '/t', '/f']);
            else process.kill(-pid, 'SIGTERM');
        } catch { /* gone already */ }
    }
    running.panel?.dispose();
    problems.clear();
    status.hide();
}

async function newPlugin() {
    const home = root();
    if (!home) return;
    const name = await vscode.window.showInputBox({ prompt: 'Name of the new plugin', value: 'my-synth',
        validateInput: text => /^[A-Za-z][A-Za-z0-9 _-]*$/.test(text) ? '' : 'Start with a letter; letters, digits, spaces, - or _' });
    if (!name) return;
    const languages = fs.readdirSync(path.join(home, 'languages'))
        .filter(folder => fs.existsSync(path.join(home, 'languages', folder, 'language.cmake')));
    const language = await vscode.window.showQuickPick(languages, { placeHolder: 'Language of the audio code' });
    if (!language) return;
    const type = await vscode.window.showQuickPick([
        { label: 'synth', description: 'plays notes' },
        { label: 'pluck', description: 'plucked strings and reverb, from the library' },
        { label: 'effects', description: 'drive, filter, echo and reverb, from the library' },
        { label: 'gain', description: 'the smallest effect' },
        { label: 'sidechain', description: 'a compressor with a second input' },
    ], { placeHolder: 'Start from' });
    if (!type) return;
    const child = hafen(home, ['new', name, '--language', language, '--type', type.label]);
    let said = '';
    child.stdout.on('data', data => said += data);
    child.stderr.on('data', data => said += data);
    const code = await new Promise(resolve => child.on('close', resolve));
    const made = said.match(/created (plugins\/[^\s/]+)\//);
    if (code || !made) {
        vscode.window.showErrorMessage(`Klanghafen: ${said.trim() || 'could not create it'}`);
        return;
    }
    const folder = path.join(home, made[1]);
    const source = JSON.parse(fs.readFileSync(path.join(folder, 'plugin.json'), 'utf8')).source;
    await vscode.window.showTextDocument(vscode.Uri.file(path.join(folder, source)));
    return folder;
}

async function sign() {
    const home = root();
    if (!home) return;
    if (process.platform !== 'darwin') {
        vscode.window.showErrorMessage('Klanghafen: signing runs on a Mac.');
        return;
    }
    const chosen = await vscode.window.showQuickPick(plugins(home), { placeHolder: 'Sign which plugin?' });
    if (!chosen) return;
    const terminal = vscode.window.createTerminal({ name: 'Klanghafen sign', cwd: home });
    terminal.show();
    terminal.sendText(`./hafen sign '${chosen.folder.replaceAll("'", "'\\''")}'`);
}

exports.activate = context => {
    output = vscode.window.createOutputChannel('Klanghafen');
    problems = vscode.languages.createDiagnosticCollection('klanghafen');
    status = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Left);
    status.command = 'klanghafen.open';
    context.subscriptions.push(output, problems, status,
        vscode.commands.registerCommand('klanghafen.open', () => open()),
        vscode.commands.registerCommand('klanghafen.new', async () => {
            const folder = await newPlugin();
            if (folder) await open(folder);
        }),
        vscode.commands.registerCommand('klanghafen.stop', stop),
        vscode.commands.registerCommand('klanghafen.sign', sign));
};

exports.deactivate = stop;
