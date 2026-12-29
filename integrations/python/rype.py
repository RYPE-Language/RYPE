"""Call a trusted Windows x64 RYPE library from Python 3.9+ using ctypes."""

import ctypes as c
from pathlib import Path


def _encode(value):
    if value is None:
        return None
    if type(value) is int:
        if not -(1 << 63) <= value < (1 << 63):
            raise OverflowError("RYPE integers are signed 64-bit values")
        return str(value).encode("ascii")
    if not isinstance(value, str):
        raise TypeError("expected a string, integer, or None")
    if "\0" in value:
        raise ValueError("RYPE strings cannot contain a NUL byte")
    return value.encode("utf-8")


class Library:
    """Keep this object alive to reuse the DLL across calls."""

    def __init__(self, path):
        self._dll = c.CDLL(str(Path(path).resolve(strict=True)))
        self._call = self._dll.rype_call
        self._call.argtypes = (c.c_char_p, c.c_int32, c.POINTER(c.c_char_p), c.POINTER(c.c_void_p))
        self._call.restype = c.c_int32
        self._free = self._dll.rype_free
        self._free.argtypes = (c.c_void_p,)
        self._free.restype = None
        self._exports = self._dll.rype_exports
        self._exports.argtypes = ()
        self._exports.restype = c.c_char_p

    def exports(self):
        """Return a dictionary of public function names and their argument counts."""
        pairs = (line.rsplit("/", 1) for line in self._exports().decode("utf-8").splitlines())
        return {name: int(count) for name, count in pairs}

    def call(self, name, *args):
        if not isinstance(name, str) or not name:
            raise ValueError("expected a function name")
        values = (c.c_char_p * len(args))(*map(_encode, args))
        result = c.c_void_p()
        status = self._call(_encode(name), len(args), values, c.byref(result))
        try:
            text = c.string_at(result).decode("utf-8") if result.value else None
            if status < 0:
                raise RuntimeError(f"{name}: {text or 'native call failed'}")
            if status == 1:
                return int(text)
            if status == 2:
                return text
            if status in (0, 3):
                return None
            raise RuntimeError(f"unexpected RYPE status {status}")
        finally:
            self._free(result)
