# Calling RYPE from Go

Copy [rype_windows_amd64.go](rype_windows_amd64.go) into a `rype` package in your Go module. Update the import path below to match your module. The binding uses the Windows x64 system loader with Go 1.21 or later. It needs no cgo or external packages.

```go
package main

import (
    "fmt"
    "example.com/rype"
)

func main() {
    lib, err := rype.Open("Example.dll")
    if err != nil { panic(err) }
    defer lib.Close()

    answer, err := lib.Call("Add", 20, 22)
    if err != nil { panic(err) }
    fmt.Println(answer) // 42
}
```

Pass the path to a trusted DLL. Arguments may be strings, signed integers or `nil`. Results are `int64`, `string`, `nil` for `NILE`, or `rype.Void{}` for an empty return. Check the error before using the result. The binding rejects invalid UTF-8 and embedded NUL, copies returned data and releases native memory even on errors.

## Run the example checks

From the repository root after building RYPE, run

```powershell
.\target\release\rype.exe compile integrations\example --name Example
Set-Location integrations\go
go run ./example ..\example\target\release\Example.dll
```

The [example program](example/main.go) checks arithmetic, UTF-8 strings, `NILE`, a signed 64-bit boundary and error handling. It exits with a failure if any result differs.
