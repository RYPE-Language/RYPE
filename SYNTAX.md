# RYPE syntax

## Contents

[Imports](#imports) · [Functions](#functions) · [Values](#values) · [Arrays and structs](#arrays-and-structs) · [References](#references) · [Classes](#classes) · [Control flow](#control-flow) · [Enums and results](#enums-and-results) · [Built-ins](#built-ins) · [Memory and bytecode](#memory-and-bytecode)

## Imports

Put `RYPE.toml` at the project root and UTF-8 `.ryp` files under `src/`.
Start each file with its own imports. Names are case-sensitive.

```ryp
using MyProject.MyFile::true;
using MyProject.Experimental::false;
```

- `::true` makes the file available and keeps all its definitions with `--exclude Unused`.
- `::false` blocks access from this file. The build omits the module unless another active file enables it.
- Use the project’s `Namespace` or its project name and the filename without `.ryp`. For nested files use `MyProject.tools.MyFile`. A unique short name also works.

See [runnable examples](Examples/) and [local libraries](CLI.md#local-libraries).

## Functions

```ryp
publ func main( {
    var int n = Func("arg", 0);
    if n is NILE {
        return "Pass an integer";
    }
    return Func("Add", n, 2);
})

func Add(var int a, b -> int {
    return a + b; // Both parameters are integers.
})
```

`Func` resolves a quoted name at compile time. An executable prints the value returned by `main`. Use `return;` for no value. Mark [DLL exports](integrations/README.md) with `publ`.

An ordinary function or method can declare `-> Type` or `-> void`. A typed value must be returned on every path. The compiler checks known types and treats a loop as potentially empty. Dynamic values and integer narrowing use the usual checked conversions. Omit the arrow to keep a dynamic return type.

Use `publ native func` for a [typed C entry point](integrations/native/README.md). Here the arrow specifies the result type for the C caller. Use `extern func` to call a C library from RYPE.

```ryp
publ native func Add(var i64 a, b -> i64 {
    return a + b;
})

extern func Abs(var i32 n -> i32) from "c" as "abs";
```

Call the import with `Func("Abs", -42)`. An unavailable symbol or failed argument conversion yields `NILE`. Match the library's C signature exactly. See [native imports](Examples/NativeImports/src/main.ryp) and the [calling conventions](integrations/native/README.md).

## Values

Use `var` for mutable bindings and `const` for immutable scalars. Top-level constants take literals. Uninitialized scalars start as `NILE`.

```ryp
const f64 Gravity = 9.81;
var f32 Speed = 3.5;
var u8 Health = 100;
var bool Running = true;
```

| Type | Values |
| --- | --- |
| `i8`, `i16`, `i32`, `i64` | Signed integers. `int` is equivalent to `i64` |
| `u8`, `u16`, `u32`, `u64` | Unsigned integers. `u32 int` still works |
| `f32`, `f64` | Finite floating-point numbers, including `2.5e-3` |
| `bool` | `true` or `false` |
| `string` | UTF-8 text |
| `u32 string` | Up to 4,294,967,295 bytes |
| `any` | Any runtime value. Use this for old code that used bare `u32` as a wildcard |

Integer division truncates toward zero. A float operand enables floating-point arithmetic. `%` accepts integers only. Narrow types check their range on assignment. Invalid conversions, arithmetic overflow and division by zero yield `NILE`.

Use `0xff` or `0b1010` for bit patterns. `& | ^ ~ << >>` operate on 64-bit words. Right shift preserves the sign for signed values. Shift counts outside 0–63 yield `NILE`.

## Arrays and structs

```ryp
publ struct Vector3( {
    var f32 X, Y, Z;
})

publ func main( {
    var [i32; 3] Coordinates = [10, 20, 30];
    var Vector3 point = Vector3 { X: Coordinates[0], Y: 20, Z: 12 };
    point.X = point.X + 1;
    return point.X + point.Y + point.Z;
})
```

Indices start at zero. Numeric arrays store elements at their declared width. Assigning an array shares its storage. Assigning a struct to a typed binding copies its fields. Omitted struct fields start as `NILE`.

Structs can contain other structs and fixed arrays. Arrays can contain structs or enums, as in `var [Instruction; 2] code;`. Initialize each record slot before writing a nested field such as `code[0].operand.value`. Typed record copies include nested records. Array fields still share storage. See [Instructions](Examples/Instructions/src/main.ryp).

## References

```ryp
func Bump(var &mut i32 n {
    *n = *n + 1;
})

publ func main( {
    var i32 Position = 41;
    Func("Bump", &mut Position);
    var &i32 Reference = &Position;
    return *Reference;
})
```

`&` allows shared reads. `&mut` gives one reference exclusive access through `*`. A local borrow lasts through its enclosing block. A borrow passed directly to a call ends when the call finishes. Forwarding a mutable reference temporarily suspends access through the original reference.

The compiler checks the binding being borrowed. Separate bindings can still share an array or dynamic object. References are limited to local bindings and internal function parameters and cannot be returned or stored in containers.

## Classes

```ryp
publ class Counter(var int start; {
    publ func Step(var int amount {
        glob start;
        return start + amount;
    })
})
```

`Func("Counter.Step", 40, 2)` creates a new instance and returns `42`. Class arguments come first. An unqualified sibling call shares the instance. `glob` accesses a field or top-level variable.

## Control flow

Use `if`, `else if`, `else` and `while` with braces. In a loop, `break;` exits the innermost loop and `continue;` starts its next iteration. Combine comparisons (`== != < <= > >=`) with `not`, `and` and `or`. Zero, `""`, `NILE` and empty returns are false.

- `x is NILE` distinguishes a missing value from zero.
- `x is type(int)` accepts integers and decimal strings.
- `x is type(string, "+", "-")` matches either operator.

## Enums and results

```ryp
enum Op( { Add(i32), Halt })

func Decode(var i32 word -> Result<Op, string> {
    if word < 0 { return Err("invalid word"); }
    if word == 0 { return Ok(Op::Halt); }
    return Ok(Op::Add(word));
})

func Evaluate(var i32 word -> Result<i32, string> {
    var Op op = Func("Decode", word)?;
    match op {
        Op::Add(n) => { return Ok(n); }
        Op::Halt => { return Ok(0); }
    }
})
```

Each variant can carry one typed value. Use a struct for multiple fields. A `match` evaluates its subject once and must cover every variant or end with `_ => { ... }`. A payload name is local to its arm. Use `Add(_)` to discard the payload. An uninitialized enum is `NILE`. Handle it with a `NILE` or wildcard arm to avoid a runtime error.

`Result<T, E>` carries `Ok(value)` or `Err(error)`. Match them with `Ok(x) => { ... }` and `Err(e) => { ... }`. Postfix `?` unwraps success or returns the error from the enclosing function. Both result types must use the same error type. Use `match` for a possibly missing result. Run [the decoder](Examples/Decode/src/main.ryp) with `rype run Examples/Decode`.

## Built-ins

Call these with `Func`, for example `Func("slice", s, 0, 3)`.

| Names | Purpose |
| --- | --- |
| `arg`, `print` | Read a zero-based argument or print a line |
| `int`, `str`, `cat` | Convert values or join text |
| `len`, `byte`, `slice` | Byte length, byte at an offset, range excluding the end |
| `parseDigits` | Read an exact span of ASCII digits as a nonnegative `i64` |
| `table`, `put`, `lookup` | Create a table, store or read a string key |

`Func("parseDigits", text, offset, count)` reads exactly `count` bytes from a zero-based byte offset. For example, `Func("parseDigits", "ID:0042!", 3, 4)` returns `42`. Leading zeros are valid. The result is `NILE` for a sign, whitespace or any other non-digit in the span, a nonpositive count, an out-of-bounds span, incorrect argument types or a value above `9223372036854775807`.

`SPACE` is one space. `get({char1 from s})` reads the first code point. `get({allchar from s after char1})` returns the rest.

## Memory and bytecode

| Call | Behavior |
| --- | --- |
| `Func("alloc", n)` | Allocate a zeroed, resizable byte buffer |
| `Func("resize", buf, n)` | Resize a dynamic buffer and zero new bytes |
| `Func("len", buf)`, `Func("sizeof", buf)` | Element count and payload bytes |
| `Func("copy", dst, i, src, j, n)` | Copy n elements between matching storage types, allowing overlap |
| `Func("fill", buf, value)` | Fill the array or buffer |
| `Func("free", buf)` | Release storage and invalidate all aliases |
| `Func("readBytes", path)` | Read a binary file into a dynamic buffer |
| `Func("writeBytes", path, buf)` | Create or replace a binary file with numeric array bytes |

Invalid reads yield `NILE`. Out-of-bounds and invalid writes leave storage unchanged.

Wrap temporary work in `scope { ... }` to reclaim storage on exit, including `return`, `break` and `continue`. Put the scope inside a loop to clean up on every iteration.

```ryp
var string saved;
scope {
    var any scratch = Func("alloc", 4096);
    saved = Func("cat", "bytes ", Func("len", scratch));
}
// saved survives and scratch has been released.
```

Values returned or stored in outer bindings and containers keep their reachable data. Writes through references, globals and class fields can retain data until program exit or the end of the library call. Overwriting a retained value does not release its arena early. Explicit `free` still invalidates all aliases.

See the [RYBC assembler and VM](Bytecode/src/main.ryp) for a complete example.
