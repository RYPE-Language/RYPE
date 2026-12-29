# Python

Use 64-bit Python 3.9+ on Windows. Copy `rype.py` next to your script. It uses only the standard library.

```python
from rype import Library

lib = Library("Example.dll")
print(lib.exports())
print(lib.call("Add", 20, 22))           # 42
print(lib.call("Greeting", "RYPE"))      # Hello, RYPE!
print(lib.call("Divide", 1, 0))          # None
```

Paths are relative to the working directory. Pass strings, signed 64-bit integers or `None`. RYPE returns Python strings, integers, or `None` for `NILE` and void. Native errors raise `RuntimeError`. Reuse the library instance for subsequent calls.
