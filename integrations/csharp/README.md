# Calling RYPE from C#

Copy [RypeLibrary.cs](RypeLibrary.cs) into a .NET 8 or newer project targeting Windows x64. The wrapper loads a trusted DLL by path with `NativeLibrary` and uses the standard .NET marshaler. No NuGet dependency or unsafe build flag is required.

```csharp
using Rype;

using var library = new RypeLibrary("Example.dll");
long answer = (long)library.Call("Add", 20, 22)!;
string greeting = (string)library.Call("Greeting", "RYPE")!;
bool dividedByZero = library.Call("Divide", 1, 0) is null;
```

Arguments may be strings, signed integers or `null`. For a single null argument use `library.Call("Name", (object?)null)` to distinguish it from a null parameter array. Results are `long`, `string`, `null` for `NILE`, or `RypeResult.Void` for an empty return. A RYPE error raises `InvalidOperationException`. The wrapper rejects embedded NUL, encodes each argument as UTF-8 and frees all returned native data, including error messages.

## Run the example checks

From the repository root after building RYPE, run

```powershell
.\target\release\rype.exe compile integrations\example --name Example
Set-Location integrations\csharp
dotnet run --artifacts-path target -- ..\example\target\release\Example.dll
```

[Program.cs](Program.cs) checks arithmetic, UTF-8, `NILE`, the signed 64-bit upper bound and recovery after a failed call. The sample targets .NET 8.
