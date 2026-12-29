'use strict';

// Scan declarations independently of diagnostics so incomplete headers still
// provide useful completions.
const builtins = new Map([
  ['arg', 'arg(index)'], ['print', 'print(value)'], ['len', 'len(value)'],
  ['slice', 'slice(text, start, end)'], ['byte', 'byte(value, index)'],
  ['parseDigits', 'parseDigits(text, offset, count)'],
  ['int', 'int(value)'], ['str', 'str(value)'], ['cat', 'cat(value, ...)'],
  ['table', 'table()'], ['put', 'put(table, key, value)'], ['lookup', 'lookup(table, key)'],
  ['alloc', 'alloc(length)'], ['free', 'free(buffer)'], ['resize', 'resize(buffer, length)'],
  ['fill', 'fill(buffer, value)'], ['copy', 'copy(dest, destIndex, src, srcIndex, count)'],
  ['sizeof', 'sizeof(value)'], ['readBytes', 'readBytes(path)'], ['writeBytes', 'writeBytes(path, buffer)']
]);
const compilerBuiltins = new Map([
  ['compiler', 'compiler()'], ['files', 'files()'], ['input', 'input(index)'],
  ['emit', 'emit(text)'], ['nativeHeader', 'nativeHeader(prototype)'], ['fail', 'fail(index, offset, message)'],
  ['section', 'section(name)'], ['depend', 'depend(name)'],
  ['library', 'library()'], ['local', 'local(index)'], ['module', 'module(index)']
]);

// Only offer ABI types in the corresponding part of a native signature.
function nativeTypes(result) {
  const types = new Map();
  const descriptions = { ptr: 'opaque pointer', buffer: 'borrowed mutable bytes',
    string: 'borrowed text (const char * and size_t)', void: 'no return value' };
  const names = ['int', 'i8', 'i16', 'i32', 'i64', 'u8', 'u16', 'u32', 'u64',
    'f32', 'f64', 'bool', 'ptr'];
  if (result) names.push('void');
  else names.push('buffer', 'string');
  for (const name of names) {
    const description = descriptions[name];
    const signature = description ? name + ' // ' + description : name;
    types.set(name, { name, signature, kind: 'Keyword', builtin: true });
  }
  return types;
}
const nativeParams = nativeTypes(false), nativeResults = nativeTypes(true);
const valueTypes = new Map(['int', 'i8', 'i16', 'i32', 'i64', 'u8', 'u16', 'u32', 'u64',
  'f32', 'f64', 'bool', 'string', 'any', 'Result'].map(name =>
  [name, { name, signature: name, kind: 'Keyword', builtin: true }]));

function openingToken(tokens, end, open, close) {
  let depth = 1;
  for (let i = end - 1; i >= 0; i--) {
    if (tokens[i].word === close) depth++;
    if (tokens[i].word === open && --depth === 0) return i;
  }
  return -1;
}

function scan(text) {
  const symbols = [], literals = [], tokens = [], imports = new Set(), initializerKeys = new Map();
  const typeSlots = [], globals = [];
  const tokenPattern = /\/\/[^\r\n]*|"(?:\\[^\r\n]|[^"\\\r\n])*"?|[A-Za-z_]\w*|0[xX][\da-fA-F]+|0[bB][01]+|\d+(?:\.\d+)?(?:[eE][+-]?\d+)?|->|=>|[^\s]/g;
  for (const match of text.matchAll(tokenPattern)) {
    const word = match[0], start = match.index;
    if (word.startsWith('//')) {
      literals.push({ start, end: start + word.length + 1 });
      continue;
    }
    if (word[0] === '"') {
      const call = tokens.at(-2)?.word === 'Func' && tokens.at(-1)?.word === '(';
      const closed = word.length > 1 && word.endsWith('"');
      literals.push({ start, end: start + word.length + (closed ? 0 : 1), call });
    }
    tokens.push({ word, start });
  }

  const top = { end: text.length + 1 };
  let scope = top;
  const word = i => tokens[i]?.word;
  const identifier = i => /^[A-Za-z_]\w*$/.test(word(i) || '');
  const symbol = (i, kind, signature) => {
    const name = word(i), start = tokens[i].start;
    const owner = ['Class', 'Struct', 'Enum'].includes(scope.owner?.kind) ? scope.owner.name : undefined;
    symbols.push({ name, start, end: start + name.length, kind, signature, scope, owner });
    return symbols.at(-1);
  };
  // Preserve the entire type in the hover, including nested Result arguments.
  function typeEnd(i) {
    if (word(i) === '&') {
      i++;
      if (word(i) === 'mut') i++;
    }
    if (word(i) === 'Result' && word(i + 1) === '<') i++;
    if (word(i) === '[' || word(i) === '<') {
      const open = word(i), close = open === '[' ? ']' : '>';
      let depth = 1;
      while (++i < tokens.length && !['{', '}', '=', '=>', ')'].includes(word(i))) {
        if (word(i) === open) depth++;
        if (word(i) === close && --depth === 0) return i + 1;
      }
      return -1;
    }
    if (!identifier(i)) return -1;
    return i + (word(i) === 'u32' && ['int', 'string', 'any'].includes(word(i + 1)) ? 2 : 1);
  }

  for (let i = 0; i < tokens.length; i++) {
    if (scope.record && identifier(i) && word(i + 1) === ':' && word(i + 2) !== ':')
      initializerKeys.set(tokens[i].start, scope.record);
    if (scope === top && word(i) === 'using' && identifier(i + 1)) {
      let module = word(++i);
      while (word(i + 1) === '.' && identifier(i + 2)) {
        module += '.' + word(i + 2);
        i += 2;
      }
      if (word(i + 1) === ':' && word(i + 2) === ':' && word(i + 3) === 'true' && word(i + 4) === ';')
        imports.add(module);
    } else if (scope.owner?.kind === 'Enum' && identifier(i) && ['{', ',', ';'].includes(word(i - 1))) {
      const member = symbol(i, 'EnumMember', scope.owner.name + '::' + word(i));
      scope.owner.fields.set(member.name, member);
      if (word(i + 1) === '(') {
        const end = typeEnd(i + 2);
        if (end > 0 && word(end) === ')') {
          member.type = text.slice(tokens[i + 2].start, tokens[end].start).trim();
          member.signature += '(' + member.type + ')';
          i = end;
        }
      }
    } else if (['class', 'struct', 'enum', 'func'].includes(word(i)) && identifier(i + 1)) {
      const kind = { class: 'Class', struct: 'Struct', enum: 'Enum', func: 'Function' }[word(i)];
      const native = scope === top && kind === 'Function' && ['native', 'extern'].includes(word(i - 1));
      const external = native && word(i - 1) === 'extern';
      const first = native ? i - 1 : i;
      const start = tokens[word(first - 1) === 'publ' ? first - 1 : first].start;
      let j = i + 2, resultType;
      while (j < tokens.length && !['{', '}', 'class', 'struct', 'enum', 'func'].includes(word(j))) {
        if (external && word(j) === ';') break;
        if (word(j) === '->') {
          const end = typeEnd(j + 1);
          if (end > 0) resultType = text.slice(tokens[j + 1].start, tokens[end]?.start).trim();
        }
        if (native && (word(j) === 'var' || word(j) === '->')) {
          typeSlots.push({ start: tokens[j].start + word(j).length, end: tokens[j + 1]?.start ?? text.length,
            choices: word(j) === 'var' ? nativeParams : nativeResults });
        }
        j++;
      }
      const signature = text.slice(start, tokens[j]?.start ?? text.length).trim().replace(/\s+/g, ' ');
      const owner = symbol(i + 1, kind, signature + (word(j) === '{' ? ' { … })' : ''));
      if (resultType) owner.type = resultType;
      if (external) {
        // Imported parameters never enter the surrounding RYPE scope.
        if (word(j) === ';') owner.end = tokens[j].start + 1;
        i = word(j) === ';' ? j : j - 1;
        continue;
      }
      if (kind === 'Struct' || kind === 'Enum') owner.fields = new Map();
      // Class and function parameters are in scope through their closing brace.
      scope = { parent: scope, owner, start: owner.start, end: top.end, body: j };
      i++;
    } else if (word(i) === '{' && scope.body !== i) {
      scope = { parent: scope, start: tokens[i].start, end: top.end };
      if (word(i - 2) === 'match' && identifier(i - 1)) scope.subject = word(i - 1);
      else if (identifier(i - 1)) scope.record = word(i - 1);
      else if (word(i - 1) === ')') {
        const open = openingToken(tokens, i - 1, '(', ')');
        if (word(open - 2) === 'match' && word(open - 1) === 'Func')
          scope.subject = word(open + 1)?.slice(1, -1);
      }
      // A pattern binding belongs only to the corresponding match arm.
      if (word(i - 1) === '=>' && word(i - 2) === ')' && identifier(i - 3) && word(i - 3) !== '_' &&
          word(i - 4) === '(' && identifier(i - 5)) {
        const first = word(i - 6) === ':' && word(i - 7) === ':' && identifier(i - 8) ? i - 8 : i - 5;
        const binding = symbol(i - 3, 'Variable', text.slice(tokens[first].start, tokens[i - 2].start + 1));
        scope.start = binding.start;
        binding.variant = { owner: first === i - 8 ? word(first) : undefined,
          name: word(i - 5), subject: scope.parent.subject };
      }
    } else if (word(i) === '}' && scope.parent) {
      scope.end = tokens[i].start + 1;
      if (scope.owner) scope.owner.end = scope.end;
      scope = scope.parent;
    } else if (word(i) === 'glob' && identifier(i + 1)) {
      globals.push({ name: word(i + 1), start: tokens[i + 1].start, scope });
    } else if (word(i) === 'var' || word(i) === 'const') {
      const keyword = word(i), first = i + 1;
      const j = typeEnd(first);
      if (!identifier(j)) continue;
      const type = text.slice(tokens[first].start, tokens[j].start).trim().replace(/\s+/g, ' ');
      const kind = keyword === 'const' ? 'Constant' :
        ['Class', 'Struct'].includes(scope.owner?.kind) ? 'Field' : 'Variable';
      i = j - 1;
      while (identifier(i + 1) && !['var', 'const'].includes(word(i + 1))) {
        i++;
        const entry = symbol(i, kind, [keyword, type, word(i)].join(' '));
        entry.type = type;
        scope.owner?.fields?.set(entry.name, entry);
        if (kind === 'Constant' && word(i + 1) === '=') {
          const value = i + (word(i + 2) === '-' ? 3 : 2);
          if (word(value + 1) === ';') entry.signature += ' = ' + text.slice(tokens[i + 2].start, tokens[value + 1].start).trim();
        }
        if (word(i + 1) !== ',') break;
        i++;
      }
    }
  }
  return { symbols, literals, imports, initializerKeys, typeSlots, tokens, globals };
}

// Innermost scopes win. Class methods can also be called by a qualified name.
function names(symbols, offset, callsOnly) {
  const results = new Map();
  for (const s of symbols) {
    if (callsOnly && s.kind !== 'Function') continue;
    if (s.owner && s.kind === 'Function' && s.signature.startsWith('publ ')) {
      const signature = s.scope.owner.signature + '\n' + s.signature;
      results.set(s.owner + '.' + s.name, { ...s, signature });
    }
    if (s.scope.parent && (offset < s.scope.start || offset >= s.scope.end)) continue;
    if (s.scope.parent && (s.kind === 'Variable' || s.kind === 'Constant') && offset < s.start) continue;
    results.set(s.name, s);
  }
  return results;
}

// Walk a chain like stack[i].header.flags backwards from the last dot.
// Skip bracketed index expressions, including any nested indexing.
function memberPath(tokens, start) {
  let i = tokens.length - 1;
  while (i >= 0 && tokens[i].start >= start) i--;
  const path = [];
  while (tokens[i]?.word === '.') {
    i--;
    if (tokens[i]?.word === ']') {
      i = openingToken(tokens, i, '[', ']') - 1;
      path.push('[]');
    }
    if (!/^[A-Za-z_]\w*$/.test(tokens[i]?.word || '')) return [];
    path.push(tokens[i--].word);
  }
  return path.reverse();
}

function payloadType(choices, variant) {
  const subject = choices.get(variant.subject)?.type;
  const result = /^Result\s*<([\s\S]+)>$/.exec(subject)?.[1];
  if (result && (variant.name === 'Ok' || variant.name === 'Err')) {
    let depth = 0;
    for (let i = 0; i < result.length; i++) {
      if (result[i] === '<') depth++;
      if (result[i] === '>') depth--;
      if (result[i] === ',' && !depth)
        return (variant.name === 'Ok' ? result.slice(0, i) : result.slice(i + 1)).trim();
    }
  }
  return choices.get(variant.owner || subject)?.fields?.get(variant.name)?.type;
}

function memberType(choices, query) {
  if (query.record) return choices.get(query.record);
  const value = choices.get(query.receiver);
  let type = value?.variant ? payloadType(choices, value.variant) : value?.type?.replace(/^&\s*(?:mut\s+)?/, '');
  for (const step of query.steps) {
    type = step === '[]' ? /^\[\s*(.+?)\s*;\s*\d+\s*\]$/.exec(type)?.[1] :
      choices.get(type)?.fields?.get(step)?.type;
  }
  return choices.get(type);
}

// A quoted string is a symbol only as the first argument to Func.
function context(index, text, offset) {
  const lit = index.literals.find(l => l.start < offset && offset < l.end);
  if (lit && !lit.call) return undefined;
  const line = text.slice(text.lastIndexOf('\n', offset - 1) + 1, offset);
  const importing = !lit && /\busing\s+[\w.]*$/.test(line);
  const allowed = lit || importing ? /[\w.]/ : /\w/;
  let start = offset, end = offset;
  while (start && allowed.test(text[start - 1])) start--;
  while (end < text.length && allowed.test(text[end])) end++;
  const prefix = lit || importing ? '' : line.slice(0, line.length + start - offset);
  const [receiver, ...steps] = /\.\s*$/.test(prefix) ? memberPath(index.tokens, start) : [];
  const record = index.initializerKeys.get(start) || /\b([A-Za-z_]\w*)\s*::\s*$/.exec(prefix)?.[1];
  const types = !lit && index.typeSlots.find(slot => slot.start <= start && start <= slot.end)?.choices;
  const global = /\bglob\s+$/.test(prefix);
  const type = /(?:\bvar\s+|->\s*)(?:&\s*(?:mut\s+)?)?(?:\[\s*)?$/.test(prefix);
  return { word: text.slice(start, end), start, end, call: !!lit, importing, receiver, steps, record, types, type, global };
}

module.exports = { builtins, compilerBuiltins, valueTypes, scan, names, context, memberType };
