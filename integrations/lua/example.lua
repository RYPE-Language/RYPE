package.cpath = "integrations/lua/target/?.dll;" .. package.cpath
local rype = require("rype")
local lib <close> = rype.open("integrations/example/target/release/Example.dll")

print(table.concat(lib:exports(), ", "))
print(lib:call("Add", 20, 22))
print(lib:call("Greeting", "RYPE"))
print(lib:call("Divide", 1, 0))
