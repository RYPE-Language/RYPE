'use strict';

const vscode = require('vscode');
const path = require('node:path');
const { builtins, compilerBuiltins, valueTypes, scan, names, context, memberType } = require('./symbols');
const { projectFor, manifestOptions, dependencySources, projectModules } = require('./project');
const { registerDiagnostics } = require('./diagnostics');

const { workspace, languages, Uri } = vscode;
const selector = { language: 'rype', scheme: 'file' };
const folderFor = doc => workspace.getWorkspaceFolder(doc.uri)?.uri.fsPath;
const range = (doc, start, end) => new vscode.Range(doc.positionAt(start), doc.positionAt(end));
const selection = (doc, s) => range(doc, s.start, s.start + s.name.length);

function activate({ subscriptions }) {
  const documents = new WeakMap(), exportsByFile = new Map(), projectFiles = new Map();
  // A restore atomically renames package directories. VS Code may report only
  // the parent directory event, without changes for each file underneath it.
  const watcher = workspace.createFileSystemWatcher('**/{*.ryp,RYPE.toml,RYPE.lock,.rype-source,target,target/packages,target/packages/*}');
  const notify = registerDiagnostics(subscriptions);
  let revision = 0;
  const reset = () => {
    revision++;
    projectFiles.clear();
    exportsByFile.clear();
  };
  function changed(uri, layout) {
    if (/(?:^|[\\/])target[\\/]packages[\\/]\./i.test(uri.fsPath)) return; // staging and archive cache
    if (layout || !/\.ryp$/i.test(uri.fsPath)) reset();
    else {
      revision++;
      exportsByFile.delete(uri.toString());
    }
    notify(uri, layout);
  }
  subscriptions.push(watcher, watcher.onDidChange(uri => changed(uri, false)),
    watcher.onDidDelete(uri => changed(uri, true)), watcher.onDidCreate(uri => changed(uri, true)),
    workspace.onDidChangeWorkspaceFolders(reset));

  function index(doc) {
    let cached = documents.get(doc);
    if (cached?.version !== doc.version) {
      const text = doc.getText();
      cached = { ...scan(text), text, version: doc.version };
      documents.set(doc, cached);
    }
    return cached;
  }

  function addBuiltins(choices, functions) {
    for (const [name, signature] of functions) {
      if (!choices.has(name)) choices.set(name, { name, signature, kind: 'Function', builtin: true });
    }
  }

  // Only index other files for a cross-file lookup or a completion request.
  // Closed files retain just exported names and offsets, never their bodies.
  async function addProjectNames(doc, choices, query, token) {
    const started = revision;
    const folder = folderFor(doc);
    if (!workspace.isTrusted || !folder) return;
    const project = await projectFor(doc.fileName, folder);
    if (!project || token.isCancellationRequested) return;
    // Complete imports from the same unsaved manifest used for live checks.
    const manifest = path.join(project, 'RYPE.toml');
    const buffer = workspace.textDocuments.find(d => d.isDirty && d.uri.scheme === 'file' &&
      path.relative(manifest, d.fileName) === '')?.getText();
    let entry = projectFiles.get(project);
    if (!entry || entry.buffer !== buffer) {
      const options = await manifestOptions(project, buffer);
      const pattern = new vscode.RelativePattern(path.join(project, 'src'), '**/*.ryp');
      const local = await workspace.findFiles(pattern, null, undefined, token);
      const related = await dependencySources(project, folder, options);
      if (token.isCancellationRequested || started !== revision) return;
      const files = local.map(uri => uri.fsPath).filter(file => !options.excluded(file));
      entry = { options, buffer, modules: projectModules(options, files, related) };
      projectFiles.set(project, entry);
    }
    if (entry.options.excluded(doc.fileName)) return;
    if (query.importing) {
      for (const [name, module] of entry.modules) {
        if (module.file === doc.fileName) continue;
        choices.set(name, { name, start: 0, kind: 'Module', uri: Uri.file(module.file),
          signature: 'using ' + name + '::true;' });
      }
      return;
    }
    if (query.call && entry.options.compiler) addBuiltins(choices, compilerBuiltins);
    const imported = new Set();
    for (const name of index(doc).imports) {
      const module = entry.modules.get(name);
      if (module) imported.add(module);
    }
    if (!imported.size) return;
    const open = new Map(workspace.textDocuments.map(d => [d.uri.toString(), d]));
    for (const module of imported) {
      if (token.isCancellationRequested || started !== revision) return;
      const uri = Uri.file(module.file);
      const key = uri.toString();
      if (key === doc.uri.toString()) continue;
      // A previously opened restored source can still have an older version
      // in its editor buffer when the package directory is swapped out.
      let visible = !module.restored && open.has(key)
        ? names(index(open.get(key)).symbols, -1, false) : exportsByFile.get(key);
      if (!visible) {
        let text;
        try {
          text = Buffer.from(await workspace.fs.readFile(uri)).toString('utf8').replace(/^\uFEFF/, '');
        } catch (e) {
          if (e.code !== 'FileNotFound' && e.code !== 'ENOENT') throw e;
          projectFiles.delete(project);
          continue;
        }
        if (token.isCancellationRequested || started !== revision) return;
        visible = names(scan(text).symbols, -1, false);
        exportsByFile.set(key, visible);
      }
      for (const [name, symbol] of visible) {
        if (query.call && symbol.kind !== 'Function') continue;
        if (!module.local && symbol.kind === 'Variable' && !query.global && !query.bound.has(name)) continue;
        if (!choices.has(name)) choices.set(name, { ...symbol, uri });
      }
    }
  }

  async function lookup(doc, position, token, complete) {
    const started = revision;
    const current = index(doc), offset = doc.offsetAt(position);
    const query = context(current, current.text, offset);
    if (!query || (!query.word && !complete)) return;
    if (query.types) return { query, choices: query.types, symbol: query.types.get(query.word) };
    query.bound = new Set(current.globals.filter(g => g.start <= offset && offset < g.scope.end).map(g => g.name));
    let choices = query.importing ? new Map() : names(current.symbols, offset, query.call);
    if (query.call) addBuiltins(choices, builtins);
    if (complete || query.receiver || query.record || !choices.has(query.word))
      await addProjectNames(doc, choices, query, token);
    if (token.isCancellationRequested || started !== revision) return;
    if (query.type) {
      choices = new Map([...valueTypes, ...[...choices].filter(([, s]) => s.kind === 'Struct' || s.kind === 'Enum')]);
      if (/->\s*$/.test(current.text.slice(0, query.start)))
        choices.set('void', { name: 'void', signature: 'void', kind: 'Keyword', builtin: true });
    } else if (query.global) {
      choices = new Map([...choices].filter(([, s]) => (s.kind === 'Variable' && !s.scope.parent) || s.kind === 'Field'));
    } else if (query.receiver || query.record) {
      const record = memberType(choices, query);
      choices = new Map();
      if (record?.fields) {
        for (const [name, field] of record.fields)
          choices.set(name, { ...field, uri: record.uri });
      }
    }
    return { query, choices, symbol: choices.get(query.word) };
  }

  subscriptions.push(languages.registerDefinitionProvider(selector, {
    async provideDefinition(doc, pos, token) {
      const symbol = (await lookup(doc, pos, token))?.symbol;
      if (!symbol || symbol.builtin) return;
      const target = symbol.uri ? await workspace.openTextDocument(symbol.uri) : doc;
      return new vscode.Location(target.uri, symbol.kind === 'Module' ? target.positionAt(0) : selection(target, symbol));
    }
  }), languages.registerHoverProvider(selector, {
    async provideHover(doc, pos, token) {
      const result = await lookup(doc, pos, token);
      if (!result?.symbol) return;
      const { symbol, query } = result;
      return new vscode.Hover({ language: 'rype', value: symbol.signature }, range(doc, query.start, query.end));
    }
  }), languages.registerCompletionItemProvider(selector, {
    async provideCompletionItems(doc, pos, token, trigger) {
      if (trigger?.triggerCharacter === ' ' &&
          !/(?:\busing|\bglob|\bvar|->)\s+$/.test(doc.lineAt(pos.line).text.slice(0, pos.character))) return;
      const result = await lookup(doc, pos, token, true);
      if (!result) return;
      const { query, choices } = result;
      if ((query.call || query.importing) && query.word.includes('.')) {
        const prefix = query.word.slice(0, query.word.lastIndexOf('.') + 1);
        for (const name of choices.keys()) if (!name.startsWith(prefix)) choices.delete(name);
      }
      return Array.from(choices, ([name, s]) => {
        const item = new vscode.CompletionItem(name, vscode.CompletionItemKind[s.kind]);
        item.detail = s.signature;
        item.range = range(doc, query.start, query.end);
        return item;
      });
    }
  }, '"', '.', ':', ' '), languages.registerDocumentSymbolProvider(selector, {
    provideDocumentSymbols(doc) {
      const outline = [], nodes = new Map();
      for (const s of index(doc).symbols) {
        const node = new vscode.DocumentSymbol(s.name, s.signature, vscode.SymbolKind[s.kind],
          range(doc, s.start, s.end), selection(doc, s));
        nodes.set(s, node);
        let scope = s.scope;
        while (scope.parent && !scope.owner) scope = scope.parent;
        (nodes.get(scope.owner)?.children || outline).push(node);
      }
      return outline;
    }
  }));
}

module.exports = { activate };
