// The Run button: the Snail spiral in the editor title bar of every window whose workspace holds a
// snail.toml. It runs `snailc run` for the project of the file being edited (the nearest
// snail.toml above it), a lone .snail file by itself, and from a tab that is not a file (a
// preview, a chat panel) the project run last or the workspace's. Alt+click runs the release
// build. A run replaces the project's previous run, which is stopped first, so a program that
// waits for input (a UCI engine) doesn't pile up.
//
// The language server: `snailc lsp`, reached through a client of the Language Server Protocol
// written here, so the extension needs no packages. It reports errors and hints as code is typed
// and answers hover, go to definition, the outline, inlay hints, completion (the fields and
// methods after a dot, and the names in scope), parameter hints while a call is typed and quick
// fixes. A snail.toml or library.toml that is saved or changed on disk is reported to it, so it
// analyzes the open files again with the new settings.
//
// Paste: Snail code pasted into a .snail file is re-indented to where it lands (reindent.js), on
// VS Code versions with the paste edit API. snail.formatOnPaste turns it off.
//
// Check on save, used when the language server is turned off or cannot start: saving or opening a
// .snail file or snail.toml runs `snailc check` for its project and shows its errors and notes in
// the Problems panel, each underlining the name it names.
//
// The compiler: snail.compilerPath may name snailc, the folder holding it or the folder a release
// was unpacked into. Left at its default, the extension finds snailc by itself (compilerPath), and
// when none is found it offers Snail: Locate snailc, which writes the setting.
'use strict';

const vscode = require('vscode');
const fs = require('fs');
const path = require('path');
const childProcess = require('child_process');
const { reindentPaste } = require('./reindent');

const Exclude = '**/{node_modules,build,.git}/**';

let lastTarget; // the last target run, for runs from a tab that is not a file

let diagnostics;                // the Problems panel entries from snailc check
const reported = new Map();     // target key -> the file URIs its last check reported
const checking = new Map();     // target key -> the snailc check process in flight
const pending = new Map();      // target key -> the timer of a check about to start
let missingCompiler = false;    // shown once when snailc cannot be started
let extensionDir;               // this extension's folder, which snailc setup may record snailc in
let serverHooked = false;       // the server's event handlers and providers are registered

function activate(context) {
    extensionDir = context.extensionPath;
    context.subscriptions.push(
        vscode.commands.registerCommand('snail.run', (uri) => run(uri, false)),
        vscode.commands.registerCommand('snail.runRelease', (uri) => run(uri, true)),
        vscode.commands.registerCommand('snail.locateCompiler', locateCompiler),
    );
    diagnostics = vscode.languages.createDiagnosticCollection('snail');
    context.subscriptions.push(
        diagnostics,
        vscode.workspace.onDidSaveTextDocument((d) => scheduleCheck(d, false)),
        vscode.workspace.onDidOpenTextDocument((d) => scheduleCheck(d, true)),
        vscode.workspace.onDidChangeConfiguration((e) => {
            if (e.affectsConfiguration('snail.checkOnSave') && !checkOnSave()) {
                diagnostics.clear();
                reported.clear();
            }
        }),
    );
    // A problem starting the server must not stop the rest of the extension from activating; check
    // on save then reports instead.
    if (vscode.workspace.getConfiguration('snail').get('languageServer', true)) {
        try {
            startServer(context);
        } catch (e) {
            console.error('snail: the language server did not start:', e);
        }
    }
    for (const d of vscode.workspace.textDocuments) scheduleCheck(d, true);
    registerPaste(context);
    // The button shows in every tab of a Snail workspace (snail.hasProject), and on .snail files
    // anywhere.
    const watcher = vscode.workspace.createFileSystemWatcher('**/snail.toml', false, true, false);
    watcher.onDidCreate(updateContext);
    watcher.onDidDelete(updateContext);
    context.subscriptions.push(watcher, vscode.workspace.onDidChangeWorkspaceFolders(updateContext));
    updateContext();
}

async function updateContext() {
    const found = await vscode.workspace.findFiles('**/snail.toml', Exclude, 1);
    await vscode.commands.executeCommand('setContext', 'snail.hasProject', found.length > 0);
}

// Returns the folder at or above `dir` that holds a snail.toml, as snailc looks for it, or
// undefined if there is none.
function projectAbove(dir) {
    for (;;) {
        if (fs.existsSync(path.join(dir, 'snail.toml'))) return dir;
        const up = path.dirname(dir);
        if (up === dir) return undefined;
        dir = up;
    }
}

// Returns what to run, as `{ dir, file? }`. snailc runs in `dir`, and `file` is a lone .snail file
// to run by itself.
async function chooseTarget(uri) {
    // The title bar passes the tab's file; the command palette passes nothing.
    if (!(uri instanceof vscode.Uri)) uri = vscode.window.activeTextEditor?.document.uri;
    if (uri && uri.scheme === 'file') {
        const dir = projectAbove(path.dirname(uri.fsPath));
        if (dir) return { dir };
        if (uri.fsPath.toLowerCase().endsWith('.snail')) {
            return { dir: path.dirname(uri.fsPath), file: path.basename(uri.fsPath) };
        }
    }
    if (lastTarget && fs.existsSync(targetPath(lastTarget))) return lastTarget;

    for (const folder of vscode.workspace.workspaceFolders ?? []) {
        if (fs.existsSync(path.join(folder.uri.fsPath, 'snail.toml'))) return { dir: folder.uri.fsPath };
    }
    const found = await vscode.workspace.findFiles('**/snail.toml', Exclude, 100);
    if (found.length === 0) return undefined;
    if (found.length === 1) return { dir: path.dirname(found[0].fsPath) };
    const items = found
        .map((f) => ({ label: vscode.workspace.asRelativePath(path.dirname(f.fsPath)), dir: path.dirname(f.fsPath) }))
        .sort((a, b) => a.label.split('/').length - b.label.split('/').length || a.label.localeCompare(b.label));
    const pick = await vscode.window.showQuickPick(items, { placeHolder: 'Which Snail project?' });
    return pick ? { dir: pick.dir } : undefined;
}

function targetPath(target) {
    return target.file ? path.join(target.dir, target.file) : target.dir;
}

async function run(uri, release) {
    const target = await chooseTarget(uri);
    if (!target) {
        vscode.window.showWarningMessage('Snail: no snail.toml or .snail file to run.');
        return;
    }
    lastTarget = target;
    const compiler = compilerPath();
    if (compiler === 'snailc' && !onPath(exeName())) {
        offerLocate('Snail: snailc is not on PATH, so the project cannot run.');
        return;
    }
    await saveSnailFiles();

    const args = ['run'];
    // A release run skips the profile-guided step a snail.toml may ask for, which trains a
    // second build and is for shipping, not for trying a change.
    if (release) args.push('-c', 'release', '--no-pgo');
    if (target.file) args.push(target.file);

    const key = targetPath(target);
    const name = target.file ?? path.basename(target.dir);
    const scope = vscode.workspace.getWorkspaceFolder(vscode.Uri.file(key))
        ?? vscode.workspace.workspaceFolders?.[0]
        ?? vscode.TaskScope.Workspace;
    const task = new vscode.Task(
        { type: 'snail', target: key, release },
        scope,
        release ? `run ${name} (release)` : `run ${name}`,
        'snail',
        new vscode.ShellExecution(compiler, args, { cwd: target.dir }),
        [],
    );
    task.presentationOptions = {
        reveal: vscode.TaskRevealKind.Always,
        focus: true, // a program reading stdin gets the keyboard
        panel: vscode.TaskPanelKind.Dedicated,
        clear: true,
        echo: true,
        showReuseMessage: false,
    };
    await stopRuns(key);
    await vscode.tasks.executeTask(task);
}

// Saves the edited .snail files and snail.toml files, so the run builds what is on screen.
async function saveSnailFiles() {
    const dirty = vscode.workspace.textDocuments.filter((d) =>
        d.isDirty && d.uri.scheme === 'file' && (d.languageId === 'snail' || /\.(snail|toml)$/i.test(d.fileName)));
    await Promise.all(dirty.map((d) => d.save()));
}

// Stops the target's running runs (debug or release) and waits up to 3 s for them to end.
async function stopRuns(key) {
    const running = () => vscode.tasks.taskExecutions.filter((e) =>
        e.task.definition.type === 'snail' && e.task.definition.target === key);
    const runs = running();
    if (runs.length === 0) return;
    for (const r of runs) r.terminate();
    for (let waited = 0; waited < 3000 && running().length > 0; waited += 50) {
        await new Promise((resolve) => setTimeout(resolve, 50));
    }
}

// ---- Check on save -------------------------------------------------------------------------------

// Returns true if check on save is in use: it is turned on and the language server is not running,
// since the server's diagnostics take its place.
function checkOnSave() {
    return !server.running && vscode.workspace.getConfiguration('snail').get('checkOnSave', true);
}

function isSnailDocument(d) {
    return d.uri.scheme === 'file' && (d.languageId === 'snail' || /\.snail$|(^|[\\/])snail\.toml$/i.test(d.fileName));
}

// Returns what `snailc check` covers for a file: its project, or the file by itself if no
// snail.toml is above it.
function checkTarget(uri) {
    const dir = projectAbove(path.dirname(uri.fsPath));
    if (dir) return { dir };
    if (/\.snail$/i.test(uri.fsPath)) return { dir: path.dirname(uri.fsPath), file: path.basename(uri.fsPath) };
    return undefined;
}

// Checks the document's project shortly after a save, so a Save All checks each project once. On
// open, only a project not yet checked is checked.
function scheduleCheck(document, onlyIfNew) {
    if (!checkOnSave() || !isSnailDocument(document)) return;
    const target = checkTarget(document.uri);
    if (!target) return;
    const key = targetPath(target);
    if (onlyIfNew && (reported.has(key) || checking.has(key) || pending.has(key))) return;
    clearTimeout(pending.get(key));
    pending.set(key, setTimeout(() => {
        pending.delete(key);
        check(target, key);
    }, 250));
}

// Runs snailc check for the target, replacing a check still running for it, and publishes what it
// reports. A check sees the files as saved on disk.
function check(target, key) {
    if (!checkOnSave()) return;
    checking.get(key)?.kill();
    const compiler = compilerPath();
    const args = ['check'];
    if (target.file) args.push(target.file);
    const env = { ...process.env, NO_COLOR: '1' };
    const child = childProcess.execFile(compiler, args, { cwd: target.dir, env, windowsHide: true, maxBuffer: 16 << 20 },
        (error, stdout, stderr) => {
            if (checking.get(key) !== child) return; // replaced by a newer check
            checking.delete(key);
            if (server.running) return; // the language server reports instead
            if (error && error.code === 'ENOENT') {
                if (!missingCompiler) {
                    missingCompiler = true;
                    offerLocate(`Snail: cannot run '${compiler}' to check the project.`);
                }
                return;
            }
            publish(key, target.dir, `${stderr}\n${stdout}`);
        });
    checking.set(key, child);
}

// "file:line:col: error: message", or "file:line: error: message" for an error clang found in the
// generated C, mapped to its Snail line. Notes are information.
const ReportLine = /^(.+?):(\d+)(?::(\d+))?: (error|warning|note): (.*)$/;

function publish(key, dir, output) {
    const byFile = new Map();
    for (const text of output.split(/\r?\n/)) {
        const m = ReportLine.exec(text);
        if (!m) continue;
        const file = path.resolve(dir, m[1]);
        // A position in the generated C, or in no file, has no source to show.
        if (!/\.(snail|toml)$/i.test(file)) continue;
        const severity = m[4] === 'error' ? vscode.DiagnosticSeverity.Error
            : m[4] === 'warning' ? vscode.DiagnosticSeverity.Warning : vscode.DiagnosticSeverity.Information;
        const line = Math.max(0, Number(m[2]) - 1);
        const column = m[3] ? Math.max(0, Number(m[3]) - 1) : 0;
        const d = new vscode.Diagnostic(wordRange(file, line, column), m[5], severity);
        d.source = 'snailc';
        if (!byFile.has(file)) byFile.set(file, []);
        byFile.get(file).push(d);
    }
    for (const uri of reported.get(key) ?? []) diagnostics.delete(uri);
    const uris = [];
    for (const [file, list] of byFile) {
        const uri = vscode.Uri.file(file);
        diagnostics.set(uri, list);
        uris.push(uri);
    }
    reported.set(key, uris);
}

// Returns the range of the name or number that starts at the column, as the carets under an error
// cover it, or one character otherwise. snailc counts columns in UTF-16 units, as VS Code does.
function wordRange(file, line, column) {
    let text = vscode.workspace.textDocuments.find((d) => d.uri.fsPath.toLowerCase() === file.toLowerCase())?.getText();
    if (text === undefined) {
        try { text = fs.readFileSync(file, 'utf8'); } catch { text = ''; }
    }
    const source = text.split(/\r?\n/)[line] ?? '';
    let end = column;
    while (end < source.length && /[A-Za-z0-9_]/.test(source[end])) end++;
    if (end === column) end = column + 1;
    return new vscode.Range(line, column, line, end);
}

// ---- Language server ----------------------------------------------------------------------------

const server = {
    process: undefined,
    running: false,
    buffer: Buffer.alloc(0),
    nextId: 1,
    replies: new Map(),     // request id -> its promise's resolve
    changes: new Map(),     // document URI -> the timer of a change not sent yet
    settings: new Map(),    // snail.toml or library.toml URI -> its change not sent yet
    settingsTimer: undefined,
    restarts: 0,
};

const SnailFiles = { language: 'snail', scheme: 'file' };

function isServerDocument(d) {
    return d.uri.scheme === 'file' && d.languageId === 'snail';
}

function startServer(context) {
    const compiler = compilerPath();
    let child;
    try {
        child = childProcess.spawn(compiler, ['lsp'], { windowsHide: true });
    } catch {
        return;
    }
    server.process = child;
    server.buffer = Buffer.alloc(0);
    child.on('error', () => serverStopped(context, child));
    child.on('exit', () => serverStopped(context, child));
    child.stdout.on('data', (data) => receive(data));
    child.stderr.on('data', () => {});

    request('initialize', { processId: process.pid, rootUri: null, capabilities: {} }).then(() => {
        if (server.process !== child) return;
        server.running = true;
        // The server's diagnostics replace those of check on save.
        diagnostics.clear();
        reported.clear();
        notify('initialized', {});
        for (const d of vscode.workspace.textDocuments) if (isServerDocument(d)) opened(d);
    });

    // A restart reuses the handlers. They are tracked here, not on context, which VS Code seals.
    if (serverHooked) return;
    serverHooked = true;
    context.subscriptions.push(
        vscode.workspace.onDidOpenTextDocument((d) => { if (server.running && isServerDocument(d)) opened(d); }),
        vscode.workspace.onDidChangeTextDocument((e) => { if (server.running && isServerDocument(e.document)) changed(e.document); }),
        vscode.workspace.onDidSaveTextDocument((d) => {
            if (!server.running) return;
            if (isSettingsFile(d.uri)) {
                settingsChanged(d.uri, FileChanged);
                return;
            }
            if (!isServerDocument(d)) return;
            flush(d);
            notify('textDocument/didSave', { textDocument: { uri: d.uri.toString() } });
        }),
        vscode.workspace.onDidCloseTextDocument((d) => {
            if (!server.running || !isServerDocument(d)) return;
            flush(d);
            notify('textDocument/didClose', { textDocument: { uri: d.uri.toString() } });
        }),
        vscode.languages.registerHoverProvider(SnailFiles, { provideHover: hoverAt }),
        vscode.languages.registerDefinitionProvider(SnailFiles, { provideDefinition: definitionAt }),
        vscode.languages.registerReferenceProvider(SnailFiles, { provideReferences: referencesAt }),
        vscode.languages.registerDocumentHighlightProvider(SnailFiles, { provideDocumentHighlights: highlightsAt }),
        vscode.languages.registerWorkspaceSymbolProvider({ provideWorkspaceSymbols: workspaceSymbols }),
        vscode.languages.registerDocumentSymbolProvider(SnailFiles, { provideDocumentSymbols: symbolsOf }),
        vscode.languages.registerInlayHintsProvider(SnailFiles, { provideInlayHints: hintsOf }),
        vscode.languages.registerCompletionItemProvider(SnailFiles, { provideCompletionItems: completionsAt }, '.'),
        vscode.languages.registerSignatureHelpProvider(SnailFiles, { provideSignatureHelp: signatureAt }, '(', ','),
        vscode.languages.registerCodeActionsProvider(SnailFiles, { provideCodeActions: codeActionsAt },
            { providedCodeActionKinds: [vscode.CodeActionKind.QuickFix] }),
        { dispose: stopServer },
    );
    // Changes to the files that say how a program is built, made in the editor or on disk, go to
    // the server, which analyzes the open documents' projects again.
    const settings = vscode.workspace.createFileSystemWatcher('**/{snail,library}.toml');
    settings.onDidCreate((uri) => settingsChanged(uri, FileCreated));
    settings.onDidChange((uri) => settingsChanged(uri, FileChanged));
    settings.onDidDelete((uri) => settingsChanged(uri, FileDeleted));
    context.subscriptions.push(settings);
}

// LSP FileChangeType values.
const FileCreated = 1;
const FileChanged = 2;
const FileDeleted = 3;

function isSettingsFile(uri) {
    return uri.scheme === 'file' && /(^|[\\/])(snail|library)\.toml$/i.test(uri.fsPath);
}

// Reports a change to a snail.toml or library.toml to the server as workspace/didChangeWatchedFiles.
// Changes are gathered for 200 ms and sent together, so a save, which both the save event and the
// file watcher report, and a Save All analyze once.
function settingsChanged(uri, type) {
    if (!server.running || !isSettingsFile(uri)) return;
    server.settings.set(uri.toString(), type);
    clearTimeout(server.settingsTimer);
    server.settingsTimer = setTimeout(() => {
        const changes = [...server.settings].map(([key, kind]) => ({ uri: key, type: kind }));
        server.settings.clear();
        if (server.running && changes.length > 0) notify('workspace/didChangeWatchedFiles', { changes });
    }, 200);
}

// Restarts a server that exits unexpectedly, up to three times. After that, check on save takes
// over.
function serverStopped(context, child) {
    if (server.process !== child) return;
    server.process = undefined;
    const wasRunning = server.running;
    server.running = false;
    for (const resolve of server.replies.values()) resolve(undefined);
    server.replies.clear();
    if (server.restarts < 3 && !server.stopping) {
        server.restarts++;
        startServer(context);
    } else if (wasRunning) {
        diagnostics.clear();
        for (const d of vscode.workspace.textDocuments) scheduleCheck(d, true);
    }
}

function stopServer() {
    if (!server.process) return;
    server.stopping = true;
    request('shutdown', null).then(() => notify('exit', null));
    const child = server.process;
    setTimeout(() => child.kill(), 1000);
}

function send(message) {
    if (!server.process) return;
    const text = JSON.stringify(message);
    server.process.stdin.write(`Content-Length: ${Buffer.byteLength(text, 'utf8')}\r\n\r\n${text}`);
}

function notify(method, params) {
    send({ jsonrpc: '2.0', method, params });
}

function request(method, params) {
    if (!server.process) return Promise.resolve(undefined);
    return new Promise((resolve) => {
        const id = server.nextId++;
        server.replies.set(id, resolve);
        send({ jsonrpc: '2.0', id, method, params });
    });
}

function receive(data) {
    server.buffer = Buffer.concat([server.buffer, data]);
    for (;;) {
        const end = server.buffer.indexOf('\r\n\r\n');
        if (end < 0) return;
        const header = /Content-Length:\s*(\d+)/i.exec(server.buffer.slice(0, end).toString('ascii'));
        const length = header ? Number(header[1]) : 0;
        if (server.buffer.length < end + 4 + length) return;
        const body = server.buffer.slice(end + 4, end + 4 + length).toString('utf8');
        server.buffer = server.buffer.slice(end + 4 + length);
        let message;
        try { message = JSON.parse(body); } catch { continue; }
        if (message.id !== undefined && server.replies.has(message.id)) {
            const resolve = server.replies.get(message.id);
            server.replies.delete(message.id);
            resolve(message.result ?? undefined);
        } else if (message.method === 'textDocument/publishDiagnostics') {
            published(message.params);
        }
    }
}

function opened(d) {
    notify('textDocument/didOpen', {
        textDocument: { uri: d.uri.toString(), languageId: 'snail', version: d.version, text: d.getText() },
    });
}

// Sends the document's text once typing has paused for 300 ms, so the server analyzes once per
// pause rather than once per keystroke.
function changed(d) {
    const key = d.uri.toString();
    clearTimeout(server.changes.get(key));
    server.changes.set(key, setTimeout(() => flush(d), 300));
}

// Sends a change still waiting for its pause, so a request sees the text on screen.
function flush(d) {
    const key = d.uri.toString();
    if (!server.changes.has(key)) return;
    clearTimeout(server.changes.get(key));
    server.changes.delete(key);
    notify('textDocument/didChange', {
        textDocument: { uri: key, version: d.version },
        contentChanges: [{ text: d.getText() }],
    });
}

const Severities = [undefined, vscode.DiagnosticSeverity.Error, vscode.DiagnosticSeverity.Warning,
    vscode.DiagnosticSeverity.Information, vscode.DiagnosticSeverity.Hint];

function toRange(r) {
    return new vscode.Range(r.start.line, r.start.character, r.end.line, r.end.character);
}

// The server's diagnostics as it sent them, by the Problems panel entry made from each, since a code
// action request sends them back with the fixes they carry.
const sentDiagnostics = new WeakMap();

function published(params) {
    const list = params.diagnostics.map((p) => {
        const d = new vscode.Diagnostic(toRange(p.range), p.message, Severities[p.severity] ?? vscode.DiagnosticSeverity.Error);
        d.source = p.source;
        sentDiagnostics.set(d, p);
        return d;
    });
    diagnostics.set(vscode.Uri.parse(params.uri), list);
}

// Asks the server for the quick fixes of the server's diagnostics in `range`: the fixes errors
// carry, the use line of an unknown name a library declares, and the library added to libs in
// snail.toml.
async function codeActionsAt(d, range, context) {
    const sent = context.diagnostics.filter((x) => sentDiagnostics.has(x));
    if (sent.length === 0) return [];
    flush(d);
    const r = await request('textDocument/codeAction', {
        textDocument: { uri: d.uri.toString() },
        range: { start: range.start, end: range.end },
        context: { diagnostics: sent.map((x) => sentDiagnostics.get(x)) },
    });
    return (r ?? []).map((a) => {
        const action = new vscode.CodeAction(a.title, vscode.CodeActionKind.QuickFix);
        action.isPreferred = a.isPreferred;
        action.diagnostics = sent.filter((x) => (a.diagnostics ?? []).some((y) => y.message === x.message));
        action.edit = new vscode.WorkspaceEdit();
        for (const [uri, edits] of Object.entries(a.edit?.changes ?? {})) {
            for (const e of edits) action.edit.replace(vscode.Uri.parse(uri), toRange(e.range), e.newText);
        }
        return action;
    });
}

function position(d, p) {
    return { textDocument: { uri: d.uri.toString() }, position: { line: p.line, character: p.character } };
}

async function hoverAt(d, p) {
    flush(d);
    const r = await request('textDocument/hover', position(d, p));
    if (!r) return undefined;
    return new vscode.Hover(new vscode.MarkdownString(r.contents.value), r.range ? toRange(r.range) : undefined);
}

// Asks the server for the completions at `p` and converts them for VS Code. LSP numbers completion
// kinds from 1, and VS Code from 0. A function or method that takes arguments is inserted with a
// placeholder for each, named as its parameter, which Tab moves between, and the parameter hints
// are shown. One that takes none is inserted by name, as Snail reads a method without arguments
// like a field. Nothing is added when a '(' already follows the name.
async function completionsAt(d, p) {
    flush(d);
    const r = await request('textDocument/completion', position(d, p));
    if (!r || !r.items) return undefined;
    const word = d.getWordRangeAtPosition(p);
    const after = d.lineAt(p.line).text.slice(word ? word.end.character : p.character);
    const callFollows = after.trimStart().startsWith('(');
    return r.items.map((i) => {
        const item = new vscode.CompletionItem(i.label, (i.kind ?? 1) - 1);
        item.detail = i.detail;
        if (i.documentation) item.documentation = new vscode.MarkdownString(i.documentation.value);
        const callable = i.kind === 2 || i.kind === 3;
        const names = callable ? parameterNames(i.detail) : [];
        if (names.length > 0 && !callFollows) {
            const holes = names.map((n, k) => `\${${k + 1}:${n}}`).join(', ');
            item.insertText = new vscode.SnippetString(`${i.label}(${holes})`);
            item.command = { command: 'editor.action.triggerParameterHints', title: 'Parameter hints' };
        }
        return item;
    });
}

// Returns the parameter names of a signature such as "fn Window.square(center: Vec2, size: f32)".
// The parameter list is the first '(' outside the compile-time parameters' brackets, to its match.
// A parameter's own type may hold parentheses and arrows, as extern fn(u64) -> *void does.
function parameterNames(signature) {
    if (!signature) return [];
    let open = -1;
    let depth = 0;
    for (let k = 0; k < signature.length && open < 0; k++) {
        if (signature[k] === '[') depth++;
        else if (signature[k] === ']') depth--;
        else if (signature[k] === '(' && depth === 0) open = k;
    }
    if (open < 0) return [];
    let close = open;
    depth = 0;
    for (; close < signature.length; close++) {
        if (signature[close] === '(') depth++;
        else if (signature[close] === ')' && --depth === 0) break;
    }
    if (close >= signature.length) return [];
    const inside = signature.slice(open + 1, close);
    const names = [];
    let start = 0;
    depth = 0;
    for (let k = 0; k <= inside.length; k++) {
        const c = inside[k];
        if (c === '(' || c === '[') depth++;
        else if (c === ')' || c === ']') depth--;
        else if (k === inside.length || (c === ',' && depth === 0)) {
            const part = inside.slice(start, k).trim().replace(/^ref /, '');
            const colon = part.indexOf(':');
            if (colon > 0) names.push(part.slice(0, colon).trim());
            start = k + 1;
        }
    }
    return names;
}

async function signatureAt(d, p) {
    flush(d);
    const r = await request('textDocument/signatureHelp', position(d, p));
    if (!r || !r.signatures || r.signatures.length === 0) return undefined;
    const help = new vscode.SignatureHelp();
    help.signatures = r.signatures.map((s) => {
        const info = new vscode.SignatureInformation(s.label,
            s.documentation ? new vscode.MarkdownString(s.documentation.value) : undefined);
        info.parameters = (s.parameters ?? []).map((q) => new vscode.ParameterInformation(q.label));
        return info;
    });
    help.activeSignature = r.activeSignature ?? 0;
    help.activeParameter = r.activeParameter ?? 0;
    return help;
}

async function definitionAt(d, p) {
    flush(d);
    const r = await request('textDocument/definition', position(d, p));
    if (!r) return undefined;
    return new vscode.Location(vscode.Uri.parse(r.uri), toRange(r.range));
}

async function referencesAt(d, p, context) {
    flush(d);
    const r = await request('textDocument/references', {
        ...position(d, p),
        context: { includeDeclaration: context.includeDeclaration },
    });
    return (r ?? []).map((l) => new vscode.Location(vscode.Uri.parse(l.uri), toRange(l.range)));
}

async function highlightsAt(d, p) {
    flush(d);
    const r = await request('textDocument/documentHighlight', position(d, p));
    return (r ?? []).map((h) => new vscode.DocumentHighlight(toRange(h.range)));
}

// Asks the server for the symbols named like `query`. The server searches every file of the open
// documents' programs, so each document's unsent change goes first.
async function workspaceSymbols(query) {
    for (const d of vscode.workspace.textDocuments) {
        if (isServerDocument(d)) flush(d);
    }
    const r = await request('workspace/symbol', { query });
    return (r ?? []).map((s) => new vscode.SymbolInformation(s.name, s.kind - 1, s.containerName ?? '',
        new vscode.Location(vscode.Uri.parse(s.location.uri), toRange(s.location.range))));
}

function toSymbol(s) {
    const symbol = new vscode.DocumentSymbol(s.name, '', s.kind - 1, toRange(s.range), toRange(s.selectionRange));
    symbol.children = (s.children ?? []).map(toSymbol);
    return symbol;
}

async function symbolsOf(d) {
    flush(d);
    const r = await request('textDocument/documentSymbol', { textDocument: { uri: d.uri.toString() } });
    return (r ?? []).map(toSymbol);
}

async function hintsOf(d, range) {
    flush(d);
    const r = await request('textDocument/inlayHint', {
        textDocument: { uri: d.uri.toString() },
        range: { start: { line: range.start.line, character: 0 }, end: { line: range.end.line, character: 0 } },
    });
    return (r ?? []).map((h) => {
        const hint = new vscode.InlayHint(new vscode.Position(h.position.line, h.position.character), h.label);
        hint.paddingLeft = true;
        return hint;
    });
}

// ---- Re-indenting pasted code -------------------------------------------------------------------

// The clipboard entry a copy from a .snail file adds: the white space before the copied text on its
// first line, when only white space is there, and whether the copy was of a whole line (an empty
// selection).
const CopiedIndent = 'application/vnd.snail.copy-indentation';

// Registers the paste edit provider that re-indents multi-line pastes into .snail files. VS Code
// versions without the paste edit API paste as they always have.
function registerPaste(context) {
    const supported = typeof vscode.languages.registerDocumentPasteEditProvider === 'function'
        && vscode.DocumentDropOrPasteEditKind !== undefined;
    if (!supported) return;
    const kind = vscode.DocumentDropOrPasteEditKind.Text.append('snail', 'reindent');
    context.subscriptions.push(vscode.languages.registerDocumentPasteEditProvider(SnailFiles, {
        prepareDocumentPaste(document, ranges, dataTransfer) {
            if (ranges.length !== 1) return;
            const start = ranges[0].start;
            const before = document.lineAt(start.line).text.slice(0, start.character);
            const copied = { indent: /^[ \t]*$/.test(before) ? before : null, wholeLine: ranges[0].isEmpty };
            dataTransfer.set(CopiedIndent, new vscode.DataTransferItem(JSON.stringify(copied)));
        },
        provideDocumentPasteEdits: (document, ranges, dataTransfer) => pasteEdits(document, ranges, dataTransfer, kind),
    }, { providedPasteEditKinds: [kind], copyMimeTypes: [CopiedIndent], pasteMimeTypes: ['text/plain'] }));
}

// Returns the paste edit that inserts the clipboard's text re-indented at the one cursor, or
// undefined to paste it as it is: with several cursors, for one line, for a whole line copied
// without a selection (which VS Code pastes above the cursor's line), or with snail.formatOnPaste
// off.
async function pasteEdits(document, ranges, dataTransfer, kind) {
    if (ranges.length !== 1 || !vscode.workspace.getConfiguration('snail', document.uri).get('formatOnPaste', true)) {
        return undefined;
    }
    const text = await dataTransfer.get('text/plain')?.asString();
    if (!text || !/[\r\n]/.test(text)) return undefined;
    let copied = null;
    try {
        copied = JSON.parse(await dataTransfer.get(CopiedIndent)?.asString() ?? 'null');
    } catch {
        copied = null;
    }
    if (copied?.wholeLine) return undefined;
    const range = ranges[0];
    let above;
    for (let line = range.start.line - 1; line >= 0 && above === undefined; line--) {
        const code = document.lineAt(line).text;
        if (code.trim().length > 0 && !code.trim().startsWith('#')) above = code;
    }
    const editor = vscode.window.visibleTextEditors.find((e) => e.document === document);
    const spaces = editor?.options.insertSpaces && typeof editor.options.tabSize === 'number';
    const tabSize = spaces ? editor.options.tabSize : 4;
    const insert = reindentPaste(text, {
        prefix: document.lineAt(range.start.line).text.slice(0, range.start.character),
        suffix: document.lineAt(range.end.line).text.slice(range.end.character),
        above,
        copiedIndent: typeof copied?.indent === 'string' ? copied.indent : undefined,
        unit: ' '.repeat(tabSize),
        eol: document.eol === vscode.EndOfLine.CRLF ? '\r\n' : '\n',
    });
    if (insert === undefined) return undefined;
    return [new vscode.DocumentPasteEdit(insert, 'Paste with Snail indentation', kind)];
}

function deactivate() {
    for (const child of checking.values()) child.kill();
    stopServer();
}

// ---- Finding snailc ------------------------------------------------------------------------------

function exeName() {
    return process.platform === 'win32' ? 'snailc.exe' : 'snailc';
}

function onPath(exe) {
    return (process.env.PATH || '').split(path.delimiter).some((d) => d && fs.existsSync(path.join(d, exe)));
}

// Returns the snailc to run: a path, or 'snailc' to take it from PATH. A setting other than the
// default is resolved as snailc itself, the folder holding it, or a release folder with bin/snailc
// in it. The default takes the snailc on PATH, else the one `snailc setup` installed this extension
// with (snailc-path.txt beside it), which works before a PATH it changed reaches VS Code, else the
// one tools/install puts in its default location.
function compilerPath() {
    const setting = (vscode.workspace.getConfiguration('snail').get('compilerPath') || '').trim();
    const exe = exeName();
    if (setting && setting !== 'snailc') return resolveCompiler(setting, exe) ?? setting;
    if (onPath(exe)) return 'snailc';
    for (const candidate of [recordedCompiler(), ...installLocations(exe)]) {
        if (candidate && fs.existsSync(candidate)) return candidate;
    }
    return 'snailc';
}

function resolveCompiler(setting, exe) {
    const given = setting.startsWith('~') ? path.join(require('os').homedir(), setting.slice(1)) : setting;
    for (const candidate of [given, path.join(given, exe), path.join(given, 'bin', exe), `${given}.exe`]) {
        try {
            if (fs.statSync(candidate).isFile()) return candidate;
        } catch {
            // not this one
        }
    }
    return undefined;
}

function recordedCompiler() {
    if (!extensionDir) return undefined;
    try {
        return fs.readFileSync(path.join(extensionDir, 'snailc-path.txt'), 'utf8').trim();
    } catch {
        return undefined;
    }
}

function installLocations(exe) {
    if (process.platform === 'win32') {
        const local = process.env.LOCALAPPDATA;
        return local ? [path.join(local, 'Programs', 'Snail', 'bin', exe)] : [];
    }
    return [path.join(require('os').homedir(), '.local', 'bin', exe)];
}

function offerLocate(message) {
    vscode.window.showWarningMessage(message, 'Locate snailc...').then((choice) => {
        if (choice) locateCompiler();
    });
}

// Snail: Locate snailc. Accepts snailc itself, its folder or a release folder, checks that it runs,
// and saves it as the user's snail.compilerPath.
async function locateCompiler() {
    const picked = await vscode.window.showOpenDialog({
        canSelectFiles: true,
        canSelectFolders: true,
        canSelectMany: false,
        openLabel: 'Use this snailc',
        title: 'snailc, the folder holding it, or the folder a Snail release was unpacked into',
    });
    if (!picked || picked.length === 0) return;
    const found = resolveCompiler(picked[0].fsPath, exeName());
    if (!found) {
        vscode.window.showErrorMessage(`Snail: no ${exeName()} in ${picked[0].fsPath} or its bin folder.`);
        return;
    }
    childProcess.execFile(found, ['version'], { windowsHide: true }, async (error, stdout) => {
        if (error) {
            vscode.window.showErrorMessage(`Snail: ${found} did not run: ${error.message}`);
            return;
        }
        await vscode.workspace.getConfiguration('snail').update('compilerPath', found, vscode.ConfigurationTarget.Global);
        missingCompiler = false;
        vscode.window.showInformationMessage(`Snail: using ${stdout.trim()} at ${found}. Reload the window to restart the language server with it.`);
    });
}

module.exports = { activate, deactivate };
