// The Run button: the Snail spiral in the editor title bar of every window whose workspace holds a
// snail.toml. It runs `snailc run` for the project of the file being edited (the nearest
// snail.toml above it), a lone .snail file by itself, and from a tab that is not a file (a
// preview, a chat panel) the project run last or the workspace's. Alt+click runs the release
// build. A run replaces the project's previous run, which is stopped first, so a program that
// waits for input (a UCI engine) doesn't pile up.
'use strict';

const vscode = require('vscode');
const fs = require('fs');
const path = require('path');

const Exclude = '**/{node_modules,build,.git}/**';

let lastTarget; // the last target run, for runs from a tab that is not a file

function activate(context) {
    context.subscriptions.push(
        vscode.commands.registerCommand('snail.run', (uri) => run(uri, false)),
        vscode.commands.registerCommand('snail.runRelease', (uri) => run(uri, true)),
    );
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

function deactivate() {}

module.exports = { activate, deactivate };
