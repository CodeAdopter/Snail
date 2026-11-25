// The Run button: the Snail spiral in the editor title bar of every window whose workspace holds a
// snail.toml. It runs `snailc run` for the project of the file being edited (the nearest
// snail.toml above it), a lone .snail file by itself, and from a tab that is not a file (a
// preview, a chat panel) the project run last or the workspace's. Alt+click runs the release
// build. A run replaces the project's previous run, which is stopped first, so a program that
// waits for input (a UCI engine) doesn't pile up.
//
// Check on save: saving or opening a .snail file or snail.toml runs `snailc check` for its project
// and shows the errors and notes in the Problems panel, each underlining the name it names.
'use strict';

const vscode = require('vscode');
const fs = require('fs');
const path = require('path');
const childProcess = require('child_process');

const Exclude = '**/{node_modules,build,.git}/**';

let lastTarget; // the last target run, for runs from a tab that is not a file

let diagnostics;                // the Problems panel entries from snailc check
const reported = new Map();     // target key -> the file URIs its last check reported
const checking = new Map();     // target key -> the snailc check process in flight
const pending = new Map();      // target key -> the timer of a check about to start
let missingCompiler = false;    // shown once when snailc cannot be started

function activate(context) {
    context.subscriptions.push(
        vscode.commands.registerCommand('snail.run', (uri) => run(uri, false)),
        vscode.commands.registerCommand('snail.runRelease', (uri) => run(uri, true)),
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
    for (const d of vscode.workspace.textDocuments) scheduleCheck(d, true);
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

// The folder at or above dir holding a snail.toml, as snailc looks for it.
function projectAbove(dir) {
    for (;;) {
        if (fs.existsSync(path.join(dir, 'snail.toml'))) return dir;
        const up = path.dirname(dir);
        if (up === dir) return undefined;
        dir = up;
    }
}

// What to run: { dir, file? }. snailc runs in dir; file is a lone .snail file to run by itself.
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
    await saveSnailFiles();

    const compiler = vscode.workspace.getConfiguration('snail').get('compilerPath') || 'snailc';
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

function checkOnSave() {
    return vscode.workspace.getConfiguration('snail').get('checkOnSave', true);
}

function isSnailDocument(d) {
    return d.uri.scheme === 'file' && (d.languageId === 'snail' || /\.snail$|(^|[\\/])snail\.toml$/i.test(d.fileName));
}

// What snailc check covers for a file: its project, or the file by itself when no snail.toml is
// above it.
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
    checking.get(key)?.kill();
    const compiler = vscode.workspace.getConfiguration('snail').get('compilerPath') || 'snailc';
    const args = ['check'];
    if (target.file) args.push(target.file);
    const env = { ...process.env, NO_COLOR: '1' };
    const child = childProcess.execFile(compiler, args, { cwd: target.dir, env, windowsHide: true, maxBuffer: 16 << 20 },
        (error, stdout, stderr) => {
            if (checking.get(key) !== child) return; // replaced by a newer check
            checking.delete(key);
            if (error && error.code === 'ENOENT') {
                if (!missingCompiler) {
                    missingCompiler = true;
                    vscode.window.showWarningMessage(`Snail: cannot run '${compiler}' to check the project; set snail.compilerPath.`);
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

// The range of the name or number that starts at the column, as the carets under an error cover
// it; one character otherwise. snailc counts columns in UTF-16 units, as VS Code does.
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

function deactivate() {
    for (const child of checking.values()) child.kill();
}

module.exports = { activate, deactivate };
