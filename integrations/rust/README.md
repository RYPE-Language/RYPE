# Calling RYPE from Rust

Copy [rype.rs](rype.rs) beside `main.rs` in a Windows x64 project. It uses the Rust standard library and the Windows loader. No additional crate, import library or build script is required.

```rust
mod rype;
use rype::{Arg, Library, Value};

fn main() -> std::io::Result<()> {
    // SAFETY: this is the trusted ABI 1 DLL from the local example build.
    let lib = unsafe { Library::open("Example.dll")? };
    let answer = lib.call("Add", &[Arg::Int(20), Arg::Int(22)])?;
    assert_eq!(answer, Value::Int(42));
    Ok(())
}
```

Loading is the one `unsafe` operation for the caller. Only open trusted DLLs implementing [RYPE ABI 1](../c/rype.h). Subsequent calls are safe and return `io::Result<Value>`. The wrapper copies results before releasing native memory and unloads the DLL on drop.

Pass `Arg::Int(i64)`, `Arg::Text(&str)` or `Arg::Nil`. Results are `Value::Int`, `Value::Text`, `Value::Nil` or `Value::Void`. A bad function name, an embedded NUL or a native error produces `Err`.

## Run the example checks

From the repository root after building RYPE, run

```powershell
.\target\release\rype.exe compile integrations\example --name Example
Set-Location integrations\rust
New-Item -ItemType Directory -Path target -Force | Out-Null
rustc --edition=2021 -O example.rs -o target\example.exe
.\target\example.exe ..\example\target\release\Example.dll
```

[example.rs](example.rs) checks arithmetic, UTF-8, `NILE`, the signed 64-bit upper bound and recovery after an error.
