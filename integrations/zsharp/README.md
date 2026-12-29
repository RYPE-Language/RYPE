# Call RYPE from Z#

This Windows x64 example uses the Z# desktop C bridge. It passes each call
directly to a compiled RYPE DLL in the ZVM process.

## Run the example

Use a bootstrapped RYPE checkout, MSVC x64 and the desktop `zsharp.exe` with
its `interop/include/zsharp_c.h` SDK. From the RYPE repository root, run

```powershell
.\target\release\rype.exe compile integrations/example --name Example
.\integrations\zsharp\build.ps1
zsharp run integrations/zsharp/Main.zsharp
```

The bridge links against the import library next to `Example.dll`. The build
script uses the active MSVC tools or the environment captured during bootstrap.
It places both DLLs in `integrations/zsharp/C`.

## Use your own library

Run `.\integrations\zsharp\build.ps1 -Library .\path\to\MyMath.dll` with
the matching `MyMath.lib` beside the DLL. Copy `C/Rype.c`, `C/Rype.zc.dll`
and `C/MyMath.dll` into the same relative locations in your Z# project.
Set the project's Z# requirement to at least `1.2.0.0`. Replace `my_project`
with your PID and import the module inside the room that uses it.

```zsharp
import c:my_project.C.Rype():

noticed brain Start[] (
    number Total = Function.call(c:C.Rype:Add[20, 22]):
    Print(Total):
)
```

The name after `C.Rype:` selects a public RYPE function. Use
`Function.call(c:C.Rype:Invoke["Counter.Step", 40, 2])` for a public class
method, with constructor arguments first. The same form accepts a function
name stored in a text variable or the literal name `"Invoke"`.

Z# text travels as UTF-8. Status values become `1` and `0`. Z# `null` maps to
`NILE`, and both `NILE` and a bare return map back to `null`. The Z# C ABI
uses doubles for numbers, so the bridge accepts whole numbers between
−9,007,199,254,740,991 and 9,007,199,254,740,991. Use decimal text for larger
integers and return them from RYPE with `Func("str", value)`.

## ZVM trials

The optional [ZvmTrials library](zvm/src/operations.ryp) exports
`Remainder` and `UtcSeconds` through the typed native ABI. From the RYPE
root, build and check it on Windows x64 with

```powershell
$rype = '.\target\release\rype.exe'
$dll = & $rype compile integrations/zsharp/zvm --lib --name ZvmTrials --exclude Unused
& $rype call $dll Remainder 1000000000000000000 7
& $rype call $dll UtcSeconds 2000-02-29 00:00:00
```

The expected results are `1` and `951782400`. Short dividends use 16-digit
groups when the intermediate values fit in a signed 64-bit integer.
Longer dividends and the largest divisors use the 32-digit loop.
On x86-64, the parser uses SSE2 and takes advantage of SSSE3 when enabled
for the target. Other targets use the portable parser. The function accepts
signed decimal dividends and nonzero divisors with magnitude at most
4,294,967,295. UTC conversion expects
`YYYY-MM-DD` and `HH:MM:SS`. Invalid or unsupported inputs return `NILE`
so the VM can fall back to C.

For a Z# trial build, use [bridge.c](zvm/bridge.c) and
[src/operations.ryp](zvm/src/operations.ryp) together in a disposable copy
of Z#'s `native/rype/` directory, keeping its `bridge.h` and `RYPE.toml`.
Run its `stage.ps1` with this RYPE checkout as `-RypeRoot` and point
`ZSHARP_RYPE_STAGE` at the fresh output. The existing CMake options
`ZSHARP_TRIAL_RYPE_REMAINDER` and `ZSHARP_TRIAL_RYPE_UTC` select the
operations independently. The VM bridge calls the native exports directly.
