'use strict';

const fs = require('node:fs/promises');
const path = require('node:path');
const { execFile } = require('node:child_process');
const exec = require('node:util').promisify(execFile);

// Keep package names independent of manifest keys. Only these two fixed
// paths may come from the extension instead of the trusted workspace.
const bundledModules = new Map([
  ['rype:gamepad', 'gamepad/controller.ryp'],
  ['rype:vr', 'vr/openxr.ryp']
]);
const bundledFolders = new Set([...bundledModules.values()].map(file => file.split('/')[0]));
const shippedSource = path.join(__dirname, 'src');
function isShippedSource(file) {
  return [...bundledModules.values()].some(name => path.relative(path.join(shippedSource, name), file) === '');
}

async function isFile(file) {
  try { return (await fs.stat(file)).isFile(); }
  catch (e) {
    if (e.code === 'ENOENT' || e.code === 'ENOTDIR') return false;
    throw e;
  }
}

function contains(dir, file) {
  const relative = path.relative(dir, file);
  return !path.isAbsolute(relative) && relative !== '..' && !relative.startsWith('..' + path.sep);
}

async function projectFor(file, folder, includeLayoutErrors = false) {
  let dir = path.dirname(file);
  while (!folder || contains(folder, dir)) {
    if (await isFile(path.join(dir, 'RYPE.toml'))) {
      return includeLayoutErrors || contains(path.join(dir, 'src'), file) ? dir : undefined;
    }
    if (dir === path.dirname(dir)) break;
    dir = path.dirname(dir);
  }
}

// Only read fields needed for indexing. The RYPE CLI validates the full project.
async function manifestOptions(project, buffer) {
  const text = buffer ?? await fs.readFile(path.join(project, 'RYPE.toml'), 'utf8');
  let section, projectName = '', namespace, exclude;
  const dependencies = new Set();
  const packages = new Map();
  for (const raw of text.split('\n')) {
    const line = raw.trim();
    if (line.startsWith('[')) {
      section = /^\[\s*(\w+)\s*\]\s*(?:#.*)?$/.exec(line)?.[1];
      if (section?.toLowerCase() === 'dependencies') section = 'dependencies';
    }
    const match = /^([\w-]+)\s*=\s*(["'])([^"']+)\2\s*(?:#.*)?$/.exec(line);
    if (section === 'dependencies' && match) {
      const [, key, , source] = match;
      if (source.startsWith('ghcr:') || /\.rypp$/i.test(source)) {
        // The source identifies a restore, never a path to open or a URL to fetch.
        if (key.length > 128 || Buffer.byteLength(source) > 4096) continue;
        if (!source.startsWith('ghcr:') && (source.startsWith('/') || /[:\\*?<>|\0]/.test(source))) continue;
        packages.set(path.join('target', 'packages', key), source);
      } else dependencies.add(source);
    }
    if (section !== 'RYPE') continue;
    if (match?.[1] === 'Project') projectName = match[3];
    if (match?.[1] === 'Namespace') namespace = match[3];
    if (match?.[1] === 'Exclude') exclude = match[3].toLowerCase();
  }
  const src = path.join(project, 'src');
  const compiler = projectName === 'RYPE';
  function excludedFolder(name) {
    const top = name.toLowerCase();
    return top === exclude || (compiler && bundledFolders.has(top));
  }
  function excluded(file) {
    const parts = path.relative(src, file).split(path.sep);
    return parts.length > 1 && excludedFolder(parts[0]);
  }
  function includes(file) {
    if (path.relative(path.join(project, 'RYPE.toml'), file) === '') return true;
    return path.extname(file).toLowerCase() === '.ryp' && contains(src, file) && !excluded(file);
  }
  namespace ??= projectName.replace(/[ .-]/g, '').replace(/^(?=\d)/, '_') || '_';
  return { compiler, namespace, src, excluded, excludedFolder, includes, exclude, dependencies, packages };
}

// A restored directory can outlive a removed or replaced lock entry. Read
// the lock once per index pass, after verifying the workspace path above it.
async function packagePins(project) {
  const file = path.join(project, 'RYPE.lock');
  try {
    const stat = await fs.lstat(file);
    if (stat.isFile() && stat.size <= 1024 * 1024) {
      const lock = JSON.parse(await fs.readFile(file, 'utf8'));
      if (lock?.Format === 1 && lock.Packages && typeof lock.Packages === 'object')
        return new Map(Object.entries(lock.Packages));
    }
  } catch (e) {
    if (!(e instanceof SyntaxError) && !['ENOENT', 'ENOTDIR', 'EACCES', 'EPERM'].includes(e.code)) throw e;
  }
  return new Map();
}

// Read direct local projects and already restored packages. Reject links before
// following any component, including the marker, manifest and src folder.
async function dependencySources(project, folder, options) {
  const files = [];
  const roots = new Set([...options.dependencies, ...options.packages.keys()]);
  if (!folder || !roots.size || /^[\\/]{2}/.test(folder)) return files;
  if (!(await fs.lstat(folder)).isDirectory()) return files;
  const seen = new Set([project]);
  let bundled, pins;
  dependency: for (const relative of roots) {
    const name = bundledModules.get(relative);
    if (name) {
      if (!bundled) {
        // The development extension loads sources from the compiler checkout.
        // The installed VSIX has its own src folder and omits pack.js.
        const src = await isFile(path.join(__dirname, 'pack.js'))
          ? path.resolve(__dirname, '../../src') : shippedSource;
        bundled = { src, namespace: 'RYPE' };
      }
      const file = path.join(bundled.src, name);
      if (await isFile(file)) files.push({ file, owner: bundled });
      continue;
    }
    if (/^[\\/]|[:\0]/.test(relative)) continue;
    const dir = path.resolve(project, relative);
    if (!contains(folder, dir) || seen.has(dir)) continue;
    seen.add(dir);
    try {
      let current = folder;
      for (const part of path.relative(folder, dir).split(path.sep)) {
        current = path.join(current, part);
        if (!(await fs.lstat(current)).isDirectory()) continue dependency;
      }
      const source = options.packages.get(relative);
      if (source) {
        pins ??= await packagePins(project);
        if (pins.get(path.basename(dir))?.Source !== source) continue;
        const marker = path.join(dir, '.rype-source');
        const stat = await fs.lstat(marker);
        if (!stat.isFile() || stat.size !== Buffer.byteLength(source) ||
            !(await fs.readFile(marker)).equals(Buffer.from(source))) continue;
      }
      if (!(await fs.lstat(path.join(dir, 'RYPE.toml'))).isFile()) continue;
      const src = path.join(dir, 'src');
      if (!(await fs.lstat(src)).isDirectory()) continue;
      const dep = await manifestOptions(dir);
      if (source && dep.namespace !== path.basename(dir)) continue;
      dep.restored = !!source;
      const queue = [src];
      for (const parent of queue) {
        for (const entry of await fs.readdir(parent, { withFileTypes: true })) {
          if (entry.name === '.git' || (parent === src && dep.excludedFolder(entry.name))) continue;
          const file = path.join(parent, entry.name);
          if (entry.isDirectory()) queue.push(file);
          else if (entry.isFile() && dep.includes(file)) files.push({ file, owner: dep });
        }
      }
    } catch (e) {
      // A missing dependency should not disable navigation in the main project.
      if (!['ENOENT', 'ENOTDIR', 'EACCES', 'EPERM'].includes(e.code)) throw e;
    }
  }
  return files;
}

// As in src/frontend/imports.ryp, full module names take precedence over short aliases.
function projectModules(options, localFiles, dependencies) {
  const paths = new Map();
  const aliases = new Map();
  function index(map, key, entry) {
    map.set(key, map.has(key) ? null : entry);
  }
  function add(file, owner) {
    const suffix = path.relative(owner.src, file).slice(0, -4).split(path.sep).join('.');
    const entry = { file, local: owner === options, restored: owner.restored };
    index(paths, owner.namespace + '.' + suffix, entry);
    const last = suffix.lastIndexOf('.');
    if (last >= 0) index(aliases, owner.namespace + suffix.slice(last), entry);
  }
  for (const file of localFiles) add(file, options);
  for (const { file, owner } of dependencies) add(file, owner);
  for (const [name, entry] of aliases) {
    if (entry && !paths.has(name)) paths.set(name, entry);
  }
  for (const [name, entry] of paths) {
    if (!entry) paths.delete(name);
  }
  return paths;
}

async function compilerFor(project, folder, configured) {
  if (configured) {
    if (!path.isAbsolute(configured)) throw new Error('Set rype.compilerPath to an absolute path.');
    return configured;
  }
  const exe = process.platform === 'win32' ? 'rype.exe' : 'rype';
  // The installed Windows extension has a known checker, even for projects
  // opened outside the compiler checkout or without a CLI on PATH.
  const bundled = path.join(__dirname, 'bin', exe);
  if (process.platform === 'win32' && await isFile(bundled)) return bundled;
  if (folder) {
    for (const root of new Set([project, folder])) {
      for (const profile of ['release', 'debug']) {
        const filename = path.join(root, 'target', profile, exe);
        if (await isFile(filename)) return filename;
      }
    }
  }
  for (const dir of (process.env.PATH || '').split(path.delimiter)) {
    if (path.isAbsolute(dir) && await isFile(path.join(dir, exe))) return path.join(dir, exe);
  }
  throw new Error('Build the RYPE CLI or set rype.compilerPath to the rype executable.');
}

function parseDiagnostics(output, project) {
  const diagnostics = [];
  for (const line of output.split(/\r?\n/)) {
    const match = /^(.*?):(\d+):(\d+):\s*error:\s*(.*)$/.exec(line);
    if (!match) continue;
    const [, file, row, column, message] = match;
    diagnostics.push({ file: path.resolve(project, file), row: Math.max(0, +row - 1),
      column: Math.max(0, +column - 1), message });
  }
  return diagnostics;
}

// The check process reads UTF-8 path/text pairs prefixed by their byte sizes.
// No shell quoting, temporary files or saves are involved.
async function check(compiler, project, buffers = [], signal) {
  const args = ['check', project];
  if (buffers.length) args.push('--stdin');
  try {
    const result = exec(compiler, args, { cwd: project, windowsHide: true, timeout: 30000, signal });
    const input = result.child.stdin;
    // An obsolete CLI or a cancelled check may close the pipe early. The
    // process result below carries the compiler's own error in that case.
    input.on('error', () => {});
    for (const { file, text } of buffers) {
      const header = Buffer.allocUnsafe(8);
      header.writeUInt32LE(Buffer.byteLength(file), 0);
      header.writeUInt32LE(Buffer.byteLength(text), 4);
      input.write(header);
      input.write(file);
      input.write(text);
    }
    input.end();
    await result;
    return [];
  } catch (e) {
    const output = (e.stderr || e.stdout || '').trim();
    if (buffers.length && /^--stdin:\d+:\d+:/.test(output)) {
      throw new Error('Rebuild the RYPE compiler for live checks or set rype.diagnostics to onSave.');
    }
    const diagnostics = parseDiagnostics(output, project);
    if (diagnostics.length) return diagnostics;
    throw new Error(output || e.message);
  }
}

module.exports = { projectFor, manifestOptions, dependencySources, projectModules, compilerFor,
  parseDiagnostics, contains, check, bundledModules, isShippedSource };
