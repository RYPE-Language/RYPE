# Call RYPE from another language

For frequent calls from C or C++, use the [typed native interface](native/README.md). The compiler generates a header with a separate C function for each `publ native func`. The [call benchmark](../benchmarks/abi/README.md) compares both interfaces.

The other host guides use the text interface and the same [example library](example/src/lib.ryp).

## Try a call

Run these commands from the repository root. If `rype` is outside your PATH, use `.\target\release\rype.exe` in its place.

```powershell
rype compile integrations/example --lib --name Example --exclude Unused
rype exports integrations/example/target/release/Example.dll
rype call integrations/example/target/release/Example.dll Add 20 22
```

The last command prints `42`. For [Math.ryp](../Examples/src/Math.ryp), pass the equation as the class constructor argument before any method arguments.

```powershell
rype compile Examples --lib --name Math
rype call Examples/target/release/Math.dll Math.ProcessEquation "6 * (5 + 2)"
```

To start your own library, run `rype new MyLib --lib`. Keep `RYPE.toml` at the project root and all `.ryp` files under `src/`. Export a `publ func` or a public method on a `publ class`. Libraries need no `main`. With `--exclude Unused`, RYPE keeps definitions reachable from exports and every file enabled by a [direct import](../SYNTAX.md#imports).

## Host guides

| Native | Managed | Scripting |
| --- | --- | --- |
| [C](c/README.md) | [C#](csharp/README.md) | [JavaScript](node/README.md#commonjs) |
| [C++](cpp/README.md) | [Java](jvm/README.md#java) | [TypeScript](node/README.md#typescript) |
| [Go](go/README.md) | [Kotlin](jvm/README.md#kotlin) | [Lua](lua/README.md) |
| [Rust](rust/README.md) | [Z#](zsharp/README.md) | [Python](python/README.md) |

## Native interface

Load only trusted libraries. [ABI 1](c/rype.h) supports signed 64-bit integers, UTF-8 strings, `NILE` and void returns. Booleans return as 0 or 1. Floats and unsigned results larger than `INT64_MAX` return as decimal text. Arrays, references, structs, tables and embedded NUL characters cannot cross this interface. Library calls on separate threads have independent runtime state. RYPE clears globals and releases temporary allocations after each invocation.

For Linux or macOS, [cross-compile a shared library](../CLI.md#cross-compile-from-windows) and use the [portable C loader](c/README.md#check-the-loader-on-linux-or-macos). Other host examples target Windows x64.

- `rype_exports` returns a borrowed list of `Name/arity` lines valid until unload.
- `rype_call(name, argc, argv, out)` takes NUL-terminated UTF-8 strings. Pass integers as decimal text and `NILE` as a null pointer. Status codes 0 through 3 mean `NILE`, integer, string and void respectively. A negative status indicates an error.
- When calling the C API directly, pass every non-null output to the same DLL's `rype_free`, including error diagnostics.
