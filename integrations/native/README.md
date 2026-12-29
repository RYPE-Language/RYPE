# Native C integration

## Call C from RYPE

Declare a function from a trusted shared library with `extern`. The quoted name after `as` selects a C symbol when it differs from the RYPE name.

```ryp
extern func Abs(var i32 value -> i32) from "c" as "abs";
extern func sqrt(var f64 value -> f64) from "m";

publ func main( {
    return Func("sqrt", Func("Abs", -1764));
})
```

Run [the example](../../Examples/NativeImports/src/main.ryp) with `rype run Examples/NativeImports`. It prints `42`. Use `extern func GetCount( -> u32) from "Example.dll";` for a function without arguments. Declarations follow the usual file import rules. To export a wrapper to other languages, define a separate `publ native func`.

Use `"c"` for the C runtime and `"m"` for the math library. Other libraries use the target's filename, such as `"Example.dll"`, `"libexample.so.1"` or `"libexample.dylib"`. Use ASCII letters, digits and underscores, with periods and hyphens allowed inside a filename. On Windows the loader searches the application directory and System32. On Linux and macOS it uses the platform's dynamic loader. Linux executables retaining extern declarations need glibc. When building the generated C yourself on Linux, link with `-ldl`.

RYPE checks argument counts at compile time and converts values before calling C. The first successful lookup caches the function address and keeps the library loaded. Missing libraries, missing symbols and failed conversions yield `NILE`. Checking or compiling a project never calls its imported functions.

The declaration must match the library's actual nonvariadic C signature. RYPE cannot verify the binary interface at runtime. A mismatch can crash the process or corrupt data. Use the scalar and pointer mappings under [Call contract](#call-contract). Imported functions return a scalar, `ptr` or `void` directly. A `string` argument expands to `const char *, size_t`, and `buffer` to `uint8_t *, size_t`. Strings need no trailing zero. C must not retain either view beyond the call. Use a small C wrapper for APIs that expect a null-terminated string or a different layout.

On Windows x64, `.\integrations\native\test-imports.ps1` builds a fixture DLL and checks pointers, byte and text views, errors and scalar conversions.

## Call RYPE from C

Use a native export for a function that the host calls repeatedly. Each export has its own C symbol, so there is no name lookup or text conversion on each direct call. For example, this declaration in `src/lib.ryp`

```ryp
publ native func Add(var i64 a, b -> i64 {
    return a + b;
})
```

produces `int32_t rype_native_Add(int64_t a0, int64_t a1, int64_t *out)`. The arrow specifies the C output type. RYPE calls still use `Func("Add", ...)` and receive the original RYPE value.

## Run the example

On Windows x64, [build the compiler](../../CLI.md) and run this from the repository root in PowerShell.

```powershell
.\integrations\native\test.ps1
```

The script builds [the library](src/lib.ryp), links [the C host](example.c) and runs its checks. To use the same library in another C or C++ project, include `target/release/Native.native.h`, link `Native.lib` and place `Native.dll` beside your executable. Keep these three generated files from the same build.

```c
#include "Native.native.h"
#include <inttypes.h>
#include <stdio.h>

int main(void) {
    int64_t answer;
    int32_t status = rype_native_Add(20, 22, &answer);
    if (status != RYPE_NATIVE_OK) return 1;
    printf("%" PRId64 "\n", answer);
    return 0;
}
```

## Embed in a C host

Run `rype emit-c integrations/native --lib --name Native --exclude Unused`. Compile the generated `Native.c` once with the matching `bootstrap/` on the C include path. Include `Native.native.h` from your C or C++ callers. The generated C includes its runtime. Do not also link the DLL into the same program.

If the same executable uses the legacy text interface too, define `RYPE_STATIC` before including `rype.h`. To test both DLL and embedded C23 builds on Windows, run `.\integrations\native\test.ps1 -Zig C:\path\to\zig.exe`.

## Call contract

The function returns a status. Read the output only on success. A `void` function takes no output pointer.

| Status | Meaning |
| --- | --- |
| `RYPE_NATIVE_OK` (0) | Success |
| `RYPE_NATIVE_NIL` (1) | `NILE`, including integer overflow |
| `RYPE_NATIVE_ARGUMENT` (−3) | Invalid argument, such as a missing output pointer |
| `RYPE_NATIVE_RESULT` (−4) | Result cannot be represented by the declared type |
| `RYPE_NATIVE_RUNTIME` (−5) | Runtime panic |

On failure the output value stays unchanged. A mutable buffer can still reflect writes from the call.

- `int` and `i64` map to `int64_t`. Other signed and unsigned widths map to their matching fixed-width C types. `f32` and `f64` map to `float` and `double`.
- Pass `bool` as a `uint8_t` containing 0 or 1. Floating-point inputs must be finite.
- A `string` borrows a `const char *` and a byte count. Embedded zeros are allowed and the native interface skips UTF-8 validation.
- A `buffer` borrows a writable `uint8_t *` and a byte count. RYPE can change its bytes. The host retains ownership, so `free` and `resize` return `NILE`. For both counted views, a null pointer requires a zero length.
- A `ptr` carries an opaque `void *`, including null. Pass a `void **` for its result.

Keep borrowed memory valid for the entire call. Lengths are `size_t` byte counts below `INT64_MAX`. For a VM, pass the current slice length and a typed divisor directly. Use the returned status to decide when to fall back to the VM's implementation. Each host thread has its own runtime state. The host coordinates access to shared writable buffers.

The compiler skips per-call panic handling and cleanup for native functions
it can prove use only local scalar values and non-allocating operations.
Argument and result checks still apply. Calls from other RYPE functions
always retain the call-depth check.

The [text interface](../c/README.md) can also call exports such as `Add` and `Next`. Signatures with `ptr` or `buffer` use the generated native interface only.
