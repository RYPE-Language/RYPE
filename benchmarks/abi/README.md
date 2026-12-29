# Windows x64 DLL call benchmark

Build the [RYPE compiler](../../CLI.md), then run this from the repository root in PowerShell.

```powershell
.\benchmarks\abi\run.ps1
```

The runner uses the compiler at `target/release/rype.exe` or a path supplied with `-Compiler`. It uses the MSVC environment saved by the bootstrap when available. Otherwise, run from an x64 Visual Studio developer shell. All outputs go under `benchmarks/abi/target/`.

The [C host](bench.c) loads both DLLs once and cycles through 256 pairs of signed integers. It checks every sum. The [C reference](native.c) and [RYPE typed export](src/lib.ryp) use the same status return and signed 64-bit output pointer. The text path calls the same RYPE function through `rype_call("Add", ...)` with preformatted decimal strings, checks the returned text and releases it.

Each path warms up for 10,000 calls. The host then rotates the order across nine trials of one million calls per path and reports median nanoseconds per call. Timing includes the loop and result checks. It excludes compilation, DLL loading, symbol lookup and input formatting. This measures call overhead for a small addition on one machine.
