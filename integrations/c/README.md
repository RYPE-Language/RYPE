# Calling RYPE from C

For typed function calls and zero-copy buffers, use the [native C interface](../native/README.md). The examples below cover the text interface.

Copy [rype.h](rype.h) into your C project. Use a shared library built for the host's operating system and architecture. The header supports Windows, Linux and macOS on x86-64 and ARM64.

## Link at build time

With MSVC, link `Example.lib` and put its matching `Example.dll` beside the executable. On Linux or macOS, link the shared library and ensure the system loader can find it at runtime.

```c
#include "rype.h"
#include <stdio.h>

int main(void) {
    const char *args[] = {"20", "22"};
    char *out = NULL;
    int32_t kind = rype_call("Add", 2, args, &out);
    if (out) {
        fputs(out, kind < 0 ? stderr : stdout);
        rype_free(out);
    }
    return kind == RYPE_INT ? 0 : 1;
}
```

## Load by path

Define `RYPE_DYNAMIC` before the first include and initialize the handle to zero. Pass a trusted path in UTF-16 on Windows or UTF-8 on Linux and macOS. On Linux and macOS, include a directory such as `./` so the loader uses the specified file.

```c
#define RYPE_DYNAMIC
#include "rype.h"
#include <stdio.h>

int main(void) {
    rype_library lib = {0};
#ifdef _WIN32
    const wchar_t *path = L"Example.dll";
#elif defined(__APPLE__)
    const char *path = "./Example.dylib";
#else
    const char *path = "./Example.so";
#endif
    if (!rype_open(&lib, path)) return 1;
    const char *args[] = {"RYPE"};
    char *out = NULL;
    int32_t kind = lib.call("Greeting", 1, args, &out);
    if (out) {
        fputs(out, kind < 0 ? stderr : stdout);
        lib.release(out);
    }
    rype_close(&lib);
    return kind == RYPE_STRING ? 0 : 1;
}
```

## Values and ownership

Function names and arguments use NUL-terminated UTF-8. Pass numbers as decimal text, booleans as `"true"` or `"false"`, and `NILE` as a null pointer. Text cannot contain embedded NUL.

| Status | Output |
| --- | --- |
| `RYPE_INT` | Decimal signed 64-bit integer, including boolean `0` or `1` |
| `RYPE_STRING` | UTF-8 text, including decimal floats and unsigned integers above `INT64_MAX` |
| `RYPE_NIL`, `RYPE_VOID` | Null pointer |
| Negative | Error diagnostic when available |

Free every non-null output, including diagnostics, with the same library's `rype_free` or `lib.release` before closing. The string returned by `rype_exports()` or `lib.exports()` is borrowed until unload. It lists one `Name/arity` per line.

## Check both modes on Windows

From the repository root in an x64 Visual Studio developer PowerShell, run

```powershell
.\target\release\rype.exe compile integrations\example --name Example
Set-Location integrations\c
New-Item -ItemType Directory -Path target -Force | Out-Null

cl /nologo /O2 /utf-8 /std:c17 /Fo:target\linked.obj /Fe:target\linked.exe example.c ..\example\target\release\Example.lib
Copy-Item -LiteralPath ..\example\target\release\Example.dll -Destination target\Example.dll
.\target\linked.exe

cl /nologo /O2 /utf-8 /std:c17 /DRYPE_DYNAMIC /Fo:target\dynamic.obj /Fe:target\dynamic.exe example.c
.\target\dynamic.exe ..\example\target\release\Example.dll
```

[example.c](example.c) checks exports, arithmetic, Unicode, `NILE`, a signed integer boundary and diagnostics for incorrect calls.

## Check the loader on Linux or macOS

With Zig available to the Windows compiler, run the command matching the host from the repository root. Replace `x86_64` or `arm64` as needed.

```powershell
.\target\release\rype.exe compile integrations\example --name Example --target linux-x86_64
.\target\release\rype.exe compile integrations\example --name Example --target macos-arm64
```

Copy the shared library from `integrations/example/target/<target>/release/` alongside `example.c` and `rype.h` on the host. On Linux with glibc, run

```sh
cc -std=c17 -O2 -DRYPE_DYNAMIC example.c -o example -ldl
./example ./Example.so
```

On macOS, run

```sh
cc -std=c17 -O2 -DRYPE_DYNAMIC example.c -o example
./example ./Example.dylib
```
