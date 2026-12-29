'use strict';

const load = require('./target/rype.node');

function text(value) {
  if (typeof value !== 'string' || value.includes('\0') || !value.isWellFormed()) {
    throw new TypeError('Expected a Unicode string without embedded NUL');
  }
  return value;
}

function encode(value) {
  if (value === null) return null;
  if (typeof value === 'string') return text(value);
  if (Number.isSafeInteger(value)) return String(value);
  if (typeof value === 'bigint' && BigInt.asIntN(64, value) === value) return String(value);
  throw new TypeError('Expected a string, null, safe integer or signed 64-bit bigint');
}

exports.open = function open(filename) {
  const dispatch = load(text(filename));
  return {
    call(name, ...args) {
      for (let i = 0; i < args.length; ++i) args[i] = encode(args[i]);
      return dispatch(text(name), ...args);
    },
    exports() {
      const list = dispatch(null).trimEnd();
      return list ? list.split(/\r?\n/) : [];
    },
    close() { dispatch(); },
  };
};
