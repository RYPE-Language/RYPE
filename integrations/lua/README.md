# Lua 5.5

Use a Windows x64 Lua 5.5 distribution with 64-bit integers, `include/lua.h`, `include/lauxlib.h`, `lib/lua55.lib` and `lua55.dll`. Run these commands in PowerShell from the repository root after building RYPE.

```powershell
.\target\release\rype.exe compile integrations/example --lib --name Example
.\integrations\lua\build.ps1
lua integrations/lua/example.lua
```

The build script uses the installation next to `lua.exe` on PATH. Set `-LuaHome 'C:\Program Files\Lua\5.5'` to choose a different installation. It loads MSVC settings from `target/msvc.env` when available. Otherwise, use a Visual Studio developer PowerShell session.

```lua
package.cpath = "integrations/lua/target/?.dll;" .. package.cpath
local rype = require("rype")
local lib <close> = rype.open("integrations/example/target/release/Example.dll")
print(table.concat(lib:exports(), ", ")) -- Add/2, Greeting/1, Divide/2
print(lib:call("Add", 20, 22))           -- 42
print(lib:call("Greeting", "RYPE"))      -- Hello, RYPE!
print(lib:call("Divide", 1, 0))          -- nil
```

For another application, place `target/rype.dll` on Lua’s C module search path and pass your own DLL path to `rype.open`. Relative paths resolve from the working directory. Keep the library open while calling its functions. The [Lua 5.5](https://www.lua.org/manual/5.5/manual.html#3.3.8) `<close>` variable releases it at scope exit. Explicit `lib:close()` is also supported.

Arguments accept UTF-8 strings, Lua integers and `nil`. Integers cross the ABI as decimal text. Results use Lua strings, integers or `nil` for `NILE`. A void function returns zero Lua values. Invalid UTF-8, embedded NUL, unsupported types and DLL diagnostics raise Lua errors. Use `pcall(lib.call, lib, "Function", ...)` to handle them.
