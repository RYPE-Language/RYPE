'use strict';

const vscode = require('vscode');
const path = require('node:path');
const fs = require('node:fs/promises');
const { projectFor, manifestOptions, compilerFor, check, contains, isShippedSource } = require('./project');

const { workspace, window, Uri, Range, Diagnostic, DiagnosticSeverity } = vscode;
const isManifest = file => path.basename(file).toLowerCase() === 'rype.toml';
const isSource = uri => uri.scheme === 'file' && (isManifest(uri.fsPath) || /\.ryp$/i.test(uri.fsPath));
const key = file => process.platform === 'win32' ? file.toLowerCase() : file;
function relevant(root, file) {
  const relative = key(path.relative(root, file));
  return relative === key('RYPE.lock') || relative === 'target' ||
    contains(path.join(root, 'target', 'packages'), file) ||
    (isManifest(file) ? key(path.dirname(file)) === key(root) : contains(path.join(root, 'src'), file));
}

// A definition opened with F12 belongs to the consuming project. Checking
// its extracted package as an independent app would lose sibling packages.
function packageOwner(project, folder) {
  const root = path.resolve(project, '../../..');
  if (folder && contains(folder, root) &&
      key(path.dirname(project)) === key(path.join(root, 'target', 'packages'))) return root;
  return project;
}

// Compiler columns count code points. VS Code positions count UTF-16 units.
function errorRange(line, row, column) {
  let start = 0;
  for (const ch of line) {
    if (column-- <= 0) break;
    start += ch.length;
  }
  const token = /^(?:"?[\w.]+|->|=>|::)/.exec(line.slice(start))?.[0];
  if (token) {
    const skip = token.startsWith('"') ? 1 : 0;
    return new Range(row, start + skip, row, start + token.length);
  }
  if (start === line.length && start) {
    start -= /[\uDC00-\uDFFF]$/.test(line) ? 2 : 1;
  }
  return new Range(row, start, row, start + (line.codePointAt(start) > 65535 ? 2 : 1));
}

async function diagnosticFor({ file, row, column, message }) {
  const doc = workspace.textDocuments.find(d => d.uri.scheme === 'file' && key(d.fileName) === key(file));
  let line;
  if (doc && row < doc.lineCount) line = doc.lineAt(row).text;
  else if (isManifest(file) || /\.ryp$/i.test(file)) {
    try { line = (await fs.readFile(file, 'utf8')).replace(/^\uFEFF/, '').split(/\r?\n/, row + 1)[row]; }
    catch { /* A diagnostic may refer to a missing manifest. */ }
  }
  const range = line === undefined ? new Range(row, column, row, column + 1) : errorRange(line, row, column);
  const diagnostic = new Diagnostic(range, message, DiagnosticSeverity.Error);
  diagnostic.source = 'RYPE';
  return { uri: doc?.uri || Uri.file(file), diagnostic };
}

// Send only unsaved buffers belonging to this project and its local dependencies.
// The CLI discovers files and validates imports from the original project paths.
async function inputs(state, live) {
  const dirty = new Map();
  if (live) {
    for (const doc of workspace.textDocuments) {
      if (doc.isDirty && isSource(doc.uri)) dirty.set(key(doc.fileName), doc);
    }
  }
  const buffers = [], roots = new Set([state.project]);
  for (const root of roots) {
    const manifest = dirty.get(key(path.join(root, 'RYPE.toml')))?.getText();
    let options;
    try { options = await manifestOptions(root, manifest); }
    catch { continue; } // The compiler reports missing manifests with their paths.
    for (const doc of dirty.values()) {
      if (options.includes(doc.fileName)) buffers.push({ file: doc.fileName, text: doc.getText() });
    }
    if (!state.folder) continue;
    for (const dep of options.dependencies) {
      if (/^[\\/]|[:\0]/.test(dep)) continue;
      const dir = path.resolve(root, dep);
      if (contains(state.folder, dir)) roots.add(dir);
    }
  }
  return { roots, buffers };
}

function registerDiagnostics(subscriptions) {
  const collection = vscode.languages.createDiagnosticCollection('rype');
  const projects = new Map();
  let generation = 0;

  // Two open projects can report the same error in a shared dependency.
  function publish(state, results) {
    const changed = new Map();
    for (const { uri } of [...state.results, ...results]) changed.set(key(uri.fsPath), uri);
    state.results = results;
    for (const [file, uri] of changed) {
      const entries = [];
      for (const project of projects.values()) {
        for (const result of project.results) {
          const d = result.diagnostic;
          if (key(result.uri.fsPath) === file &&
              !entries.some(e => e.message === d.message && e.range.isEqual(d.range))) entries.push(d);
        }
      }
      if (entries.length) collection.set(uri, entries);
      else collection.delete(uri);
    }
  }

  function cancel(state) {
    clearTimeout(state.timer);
    state.controller?.abort();
  }

  async function run(state, live, manual) {
    const controller = new AbortController();
    const { signal } = controller;
    state.controller = controller;
    try {
      const config = workspace.getConfiguration('rype', Uri.file(state.project));
      const compiler = await compilerFor(state.project, state.folder, config.get('compilerPath'));
      const { roots, buffers } = await inputs(state, live);
      if (signal.aborted || !workspace.isTrusted) return;
      state.roots = roots;
      const errors = await check(compiler, state.project, buffers, signal);
      const results = await Promise.all(errors.map(diagnosticFor));
      if (signal.aborted) return;
      publish(state, results);
      state.warning = undefined;
      if (manual) window.setStatusBarMessage(results.length
        ? 'RYPE found errors. See the Problems panel.' : 'RYPE project checked successfully', 4000);
    } catch (error) {
      if (signal.aborted) return;
      publish(state, []);
      if (manual) window.showErrorMessage('RYPE: ' + error.message);
      else if (state.warning !== error.message) {
        state.warning = error.message;
        window.showWarningMessage('RYPE: ' + error.message);
      }
    }
  }

  function schedule(state, event) {
    cancel(state);
    const mode = workspace.getConfiguration('rype', Uri.file(state.project)).get('diagnostics', 'onType');
    if (event === 'manual') return run(state, true, true);
    if (mode === 'off' || (mode === 'onSave' && event === 'edit')) {
      publish(state, []);
      return;
    }
    state.timer = setTimeout(() => run(state, mode === 'onType', false), event === 'edit' ? 350 : 80);
  }

  async function open(doc, manual = false) {
    if (!workspace.isTrusted || !doc || !isSource(doc.uri)) return;
    // F12 can open an extension resource outside the consuming project.
    if (isShippedSource(doc.fileName)) {
      if (manual) window.showInformationMessage('Check this bundled module from a project that imports it.');
      return;
    }
    const revision = generation;
    try {
      const folder = workspace.getWorkspaceFolder(doc.uri)?.uri.fsPath;
      let project = await projectFor(doc.fileName, folder, true);
      if (revision !== generation || doc.isClosed) return;
      if (!project) {
        if (manual) window.showWarningMessage('Open a .ryp file in a project containing RYPE.toml.');
        else if (!isManifest(doc.fileName) && workspace.getConfiguration('rype', doc.uri).get('diagnostics') !== 'off') {
          const missing = new Diagnostic(new Range(0, 0, 0, 1),
            'No RYPE.toml found. Open the project root and put .ryp files under src/.', DiagnosticSeverity.Warning);
          missing.source = 'RYPE';
          collection.set(doc.uri, [missing]);
        }
        return;
      }
      project = packageOwner(project, folder);
      let state = projects.get(key(project));
      if (!state) {
        state = { project, folder, docs: new Set(), roots: new Set([project]), results: [] };
        projects.set(key(project), state);
      }
      state.docs.add(doc);
      if (manual) {
        const manifest = path.join(project, 'RYPE.toml');
        const buffer = workspace.textDocuments.find(d => d.isDirty && key(d.fileName) === key(manifest));
        const options = await manifestOptions(project, buffer?.getText());
        if (revision !== generation || doc.isClosed) return;
        if (options.excluded(doc.fileName)) {
          return window.showWarningMessage('RYPE.toml excludes this file from the project.');
        }
      }
      return schedule(state, manual ? 'manual' : 'open');
    } catch (error) {
      if (manual) window.showErrorMessage('RYPE: ' + error.message);
    }
  }

  function changed(uri, event) {
    if (!workspace.isTrusted || uri.scheme !== 'file' ||
        (event !== 'layout' && event !== 'disk' && !isSource(uri))) return;
    for (const state of projects.values()) {
      if ([...state.roots].some(root => event === 'layout' ? contains(root, uri.fsPath) : relevant(root, uri.fsPath)) ||
          [...state.docs].some(doc => key(doc.fileName) === key(uri.fsPath))) schedule(state, event);
    }
  }

  function close(doc) {
    if (!isSource(doc.uri)) return;
    if (!projects.size || ![...projects.values()].some(state => state.docs.has(doc))) collection.delete(doc.uri);
    for (const state of projects.values()) {
      if (state.docs.delete(doc) && !state.docs.size) {
        cancel(state);
        projects.delete(key(state.project));
        publish(state, []);
      }
    }
    changed(doc.uri, 'close');
  }

  function reset() {
    generation++;
    for (const state of projects.values()) cancel(state);
    projects.clear();
    collection.clear();
  }
  function restart() {
    reset();
    for (const doc of workspace.textDocuments) open(doc);
  }
  subscriptions.push({ dispose: reset }, collection,
    workspace.onDidOpenTextDocument(doc => open(doc)),
    workspace.onDidChangeTextDocument(e => { if (e.contentChanges.length) changed(e.document.uri, 'edit'); }),
    workspace.onDidSaveTextDocument(doc => changed(doc.uri, 'save')),
    workspace.onDidCloseTextDocument(close),
    workspace.onDidGrantWorkspaceTrust(restart),
    workspace.onDidChangeWorkspaceFolders(restart),
    workspace.onDidChangeConfiguration(e => { if (e.affectsConfiguration('rype')) restart(); }),
    vscode.commands.registerCommand('rype.check', () => open(window.activeTextEditor?.document, true)));
  restart();
  return (uri, layout) => {
    if (layout && isManifest(uri.fsPath) && !/[\\/]target[\\/]packages[\\/]/i.test(uri.fsPath)) restart();
    else changed(uri, layout ? 'layout' : 'disk');
  };
}

module.exports = { registerDiagnostics };
