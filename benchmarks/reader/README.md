# Bytecode reader benchmark

This test reads 4,096 instructions from 12,284 bytes. It sums signed little-endian operands for `PUSH_STATUS` (15) and counts `NOT` instructions (38). It checks the checksum on every pass. It measures decoding in memory and excludes file loading, opcode execution and the rest of ZVM.

## Run

From the RYPE root in PowerShell, [build the compiler](../../CLI.md#build-the-compiler), then run the checks.

```powershell
.\benchmarks\reader\test.ps1
.\benchmarks\reader\test.ps1 -Time -WithWSL
```

The first command checks correctness and heap requests on Windows x64 with MSVC. The second adds timings and repeats the test with GCC under WSL. Omit `-WithWSL` for Windows alone. CSVs go to this project's `target` directory.

- [RYPE readers](src/probe.ryp) use a borrowed view, a borrowed buffer or typed error handling at different points in the loop.
- The [C host](host.c) checks 104 inputs per reader, including truncated operands, invalid opcodes and signed limits. The timed build rotates the order of the seven readers over 21 rounds.
- The [allocation counter](count.c) intercepts heap operations in the generated library and runtime in a separate build. Each reader must request zero heap allocations for the measured valid block. These counts exclude host storage, stack space, thread-local frames and total process memory.
- The test also builds two libraries with an extra export that compares two fresh `Op::Push(42)` values. Both libraries check distinct identities and zero heap requests in the readers, with and without `--exclude Unused`. The comparison runs before the counters reset.

## What the optimization covers

RYPE stores a small variant's type and arm in the tag word and leaves the payload word intact. A scalar or unit variant and an enclosing `Result` can fit in the same two-word value. Tag capacity, nesting depth and payload lifetime determine when the runtime falls back to a record. Strings, records and arrays still use the existing lifetime rules.

An alias compares equal to the original enum. Two fresh instances compare unequal even with identical payloads. The compiler keeps records for functions that can observe that distinction and for functions that may exchange variants with them through calls, globals or class fields. This analysis is conservative for containers and dynamic values. Using the same enum type elsewhere or sharing a caller that only receives numbers does not by itself force the reader to allocate.

Each thread has eight reusable scope frames. Deeper scopes can allocate a frame. Creating a buffer or a string inside a scope can still allocate storage. The [variant tests](../../tests/variants.ps1) and [scope tests](../../tests/scope.ps1) exercise those cases separately.
