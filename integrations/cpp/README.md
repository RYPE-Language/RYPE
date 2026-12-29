# Calling RYPE from C++

Copy [rype.hpp](rype.hpp) and [rype.h](../c/rype.h) into your Windows x64 project's include directory. Include `rype.hpp` first. It selects dynamic loading and needs C++17. A `rype::Library` owns the DLL handle, copies returned data and releases native memory even when an exception is thrown.

```cpp
#include "rype.hpp"
#include <iostream>

int main() {
    rype::Library library(L"Example.dll");
    auto answer = library.call("Add", {20, 22});
    std::cout << std::get<std::int64_t>(answer) << '\n';
    auto greeting = library.call("Greeting", {"RYPE"});
    std::cout << std::get<std::string>(greeting) << '\n';
}
```

Pass a trusted DLL path. Use UTF-8 strings, signed integers or `nullptr` for arguments. Results are a `std::variant` containing `std::int64_t`, `std::string`, `std::nullptr_t` for `NILE`, or `rype::Void` for an empty return. Use `std::holds_alternative` to check the type when it can vary.

`library.exports()` returns a copy of the exported names and argument counts. A failed native call throws `rype::Error` with the status in `status` and the diagnostic in `what()`. An embedded NUL in a `std::string` raises `std::invalid_argument`.

## Run the example checks

From the repository root in an x64 Visual Studio developer PowerShell, run

```powershell
.\target\release\rype.exe compile integrations\example --name Example
Set-Location integrations\cpp
New-Item -ItemType Directory -Path target -Force | Out-Null
cl /nologo /O2 /utf-8 /std:c++17 /EHsc /I..\c /Fo:target\example.obj /Fe:target\example.exe example.cpp
.\target\example.exe ..\example\target\release\Example.dll
```

[example.cpp](example.cpp) checks exports, arithmetic, UTF-8, `NILE`, the signed 64-bit upper bound and recovery after exceptions.
