# Node.js and TypeScript

This Windows x64 adapter calls a RYPE DLL synchronously in the Node process. Build once from the repository root with Node.js 24 and the MSVC x64 tools. The build script uses the compiler's `target/msvc.env` when present. Otherwise, use a Visual Studio developer PowerShell session.

```powershell
.\target\release\rype.exe compile integrations/example --lib --name Example
.\integrations\node\build.ps1
node integrations/node/example.ts
```

## CommonJS

```js
const { open } = require('./integrations/node');
const lib = open('integrations/example/target/release/Example.dll');
try {
  console.log(lib.exports());                      // ['Add/2', 'Greeting/1', 'Divide/2']
  console.log(lib.call('Add', 20, 22));            // 42
  console.log(lib.call('Greeting', 'RYPE'));       // Hello, RYPE!
  console.log(lib.call('Divide', 1, 0));           // null
} finally {
  lib.close();
}
```

## TypeScript

Use `import { open, type RypeLibrary } from './integrations/node/index.js'`. See [example.ts](example.ts) and the [type declarations](index.d.ts). To use the adapter in another application, copy `index.js`, `index.d.ts` and `target/rype.node` together, preserving the `target` subdirectory. Point `open` at your DLL. Relative DLL paths resolve from the process working directory.

- Arguments accept strings, `null`, safe integer numbers and signed 64-bit bigints. Both integer types cross the ABI as decimal text.
- Results use `number` for safe integers, `bigint` for larger magnitudes, `string` for text, `null` for `NILE` and `undefined` for void.
- Invalid arguments, embedded NUL, unpaired surrogates and DLL diagnostics throw exceptions. `close()` is idempotent. Keep the library open across repeated calls.

The native adapter resolves its [Node-API](https://nodejs.org/api/n-api.html) functions directly from `node.exe`. It needs no npm dependencies, Node development headers or import library.
