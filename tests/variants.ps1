param([string]$Compiler = "$PSScriptRoot\..\target\release\rype.exe")

$ErrorActionPreference = 'Stop'
$project = Join-Path $PSScriptRoot '..\target\tests\variants'
[void](New-Item -ItemType Directory -Force -Path "$project\src")
[IO.File]::WriteAllText("$project\RYPE.toml", @'
[RYPE]
Project = "Variants"
Version = "0.1.0"
'@)

# Compare extracted payloads here. Identity comparisons have their own program.
$source = "$project\src\main.ryp"
$program = @'
enum Op( { Push(i64), Wide(u64), Flag(bool), Halt, Byte(u8) })
enum Other( { Push(i64), Wide(u64), Flag(bool), Halt, Byte(u8) })
struct Packet( { var Op op; var Result<Op, i32> result; })
enum Mixed( { Float(f64), Text(string), Data(Packet), Nested(Op) })

func Value(var Op op -> i64 {
    match op {
        Push(n) => { if n is NILE { return -10; } return n; }
        Wide(u) => { if u == 0xffffffffffffffff { return 64; } return -1; }
        Flag(b) => { if b is NILE { return -2; } if b { return 1; } return 0; }
        Halt => { return 9; }
        Byte(n) => { if n is NILE { return -3; } return n; }
        NILE => { return -4; }
    }
})

func Decode(var i64 n -> Result<Op, i32> {
    if n == 0 { return NILE; }
    if n < 0 { return Err(-2147483648); }
    return Ok(Op::Push(n));
})

func Convert(var i64 n -> Result<i64, i32> {
    scope {
        var Op op = Func("Decode", n)?;
        return Ok(Func("Value", op));
    }
})

publ native func Probe(var i64 n -> i64 {
    match Func("Convert", n) {
        Ok(v) => { return v; }
        Err(e) => { return e; }
    }
})

publ native func Invalid( -> i64 { return Op::Push(42); })

func ReadText( -> Result<int, Mixed> {
    scope { return Err(Mixed::Text(Func("cat", "bad ", 42))); }
})
func Forward( -> Result<bool, Mixed> {
    scope {
        var int n = Func("ReadText")?;
        return Ok(n == 42);
    }
})

// The outer record must retain the two compact inner layers across cleanup.
func Deep(var int depth -> Result<Result<Op, int>, int> {
    if depth > 0 { return Func("Deep", depth - 1); }
    scope { return Ok(Ok(Op::Wide(18446744073709551615))); }
})

publ func main( {
    match Func("Deep", 4) {
        Ok(inner) => {
            match inner {
                Ok(op) => { if Func("Value", op) != 64 { return "deep payload"; } }
                Err(_) => { return "inner error"; }
            }
        }
        Err(_) => { return "outer error"; }
    }
    var Op missing;
    if Func("Value", missing) != -4 or Func("Value", Op::Push(NILE)) != -10 { return "missing"; }
    if Func("Value", Op::Byte(256)) != -3 or Func("Value", Op::Byte(255)) != 255 { return "u8"; }
    if Func("Value", Op::Push(-9223372036854775808)) != -9223372036854775808 { return "i64"; }
    if Func("Value", Op::Flag(false)) != 0 or Func("Value", Op::Flag(true)) != 1 { return "bool"; }
    var Op zero = Op::Push(0);
    if not zero or Func("str", zero) != "<struct>" or zero is type(int) { return "opaque value"; }
    var Result<Op, i32> empty = Ok(NILE);
    match empty { Ok(op) => { if not (op is NILE) { return "nil payload"; } } _ => { return "nil result"; } }
    var i64 errorCode = Func("Probe", -1);
    var i64 success = Func("Probe", 42);
    if errorCode != -2147483648 or success != 42 { return "propagation"; }

    var [Op; 3] ops;
    var [any; 2] values;
    var Packet saved;
    var any map = Func("table");
    scope {
        var Op wide = Op::Wide(18446744073709551615);
        Func("fill", ops, wide);
        ops[1] = Op::Halt;
        Func("copy", ops, 2, ops, 1, 1);
        values[0] = wide;
        values[1] = Other::Wide(18446744073709551615);
        var Packet original = Packet { op: wide, result: Func("Decode", 9223372036854775807) };
        saved = original;
        Func("put", map, "data", Mixed::Data(original));
        Func("put", map, "nested", Mixed::Nested(wide));
        Func("put", map, "result", original.result);
        Func("put", map, "error", Func("Forward"));
        original.op = Op::Halt;
    }
    if Func("Value", ops[0]) != 64 or Func("Value", ops[2]) != 9 { return "array fill/copy"; }
    var any alias = ops;
    alias[0] = values[1];
    if Func("Value", ops[0]) != 64 or Func("Value", values[1]) != -4 { return "enum identity"; }
    if Func("Value", values[0]) != 64 or Func("Value", saved.op) != 64 { return "escaped enum"; }
    match saved.result {
        Ok(op) => { if Func("Value", op) != 9223372036854775807 { return "nested i64"; } }
        _ => { return "saved result"; }
    }
    var Result<Other, i32> wrong = Func("lookup", map, "result");
    if not (wrong is NILE) { return "result type"; }
    var Mixed data = Func("lookup", map, "data");
    match data {
        Data(p) => { if Func("Value", p.op) != 64 { return "copied payload"; } }
        _ => { return "record"; }
    }
    var Mixed nested = Func("lookup", map, "nested");
    match nested { Nested(op) => { if Func("Value", op) != 64 { return "nested"; } } _ => { return "enum"; } }
    match Mixed::Float(-1.25) { Float(x) => { if x != -1.25 { return "float"; } } _ => { return "tag"; } }
    var Result<bool, Mixed> error = Func("lookup", map, "error");
    match error {
        Err(e) => { match e { Text(s) => { return s; } _ => { return "text"; } } }
        _ => { return "escaped error"; }
    }
})
'@
[IO.File]::WriteAllText($source, $program)
foreach ($mode in 'release', 'debug') {
    $options = @('--exclude','Unused')
    if ($mode -eq 'debug') { $options += '--debug' }
    $output = & $Compiler run $project @options 2>&1
    if ($LASTEXITCODE -or @($output)[-1] -cne 'bad 42') { throw "Variant checks failed in $mode. $output" }
}

# A missing Result traps at '?'. The next invocation must still succeed.
$output = & $Compiler compile $project --name Variants --lib --exclude Unused 2>&1
if ($LASTEXITCODE) { throw "Variant library build failed. $output" }
$bin = "$project\target\release"
[IO.File]::WriteAllText("$bin\host.c", @'
#include "Variants.native.h"
int main(void) {
    int64_t out = 99;
    if (rype_native_Invalid(&out) != RYPE_NATIVE_RESULT || out != 99) return 1;
    if (rype_native_Probe(0, &out) != RYPE_NATIVE_RUNTIME || out != 99) return 2;
    if (rype_native_Probe(-1, &out) != RYPE_NATIVE_OK || out != INT32_MIN) return 3;
    if (rype_native_Probe(INT64_MAX, &out) != RYPE_NATIVE_OK || out != INT64_MAX) return 4;
    return 0;
}
'@)
$saved = @($env:PATH, $env:INCLUDE, $env:LIB)
try {
    foreach ($line in Get-Content -Encoding UTF8 -LiteralPath "$PSScriptRoot\..\target\msvc.env") {
        if ($line -match '^(PATH|INCLUDE|LIB)=(.*)$') {
            [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2])
        }
    }
    & cl.exe /nologo /std:c17 "$bin\host.c" "$bin\Variants.lib" "/Fo$bin\host.obj" "/Fe$bin\host.exe"
    if ($LASTEXITCODE) { throw 'Variant host compilation failed' }
    & "$bin\host.exe"
    if ($LASTEXITCODE) { throw "Variant ABI check $LASTEXITCODE failed" }
} finally {
    $env:PATH, $env:INCLUDE, $env:LIB = $saved
}

# Typed variables preserve the variant. Storage with record copy semantics
# creates distinct values even when all tags and payloads are identical.
try {
    [IO.File]::WriteAllText($source, @'
enum Op( { Push(i64), Halt })
struct Box( { var Op value; var any raw; })
func Pass(var any value { scope { return value; } })
func Wrap(var Op value -> Result<Op, int> { scope { return Ok(value); } })
func Rewrap(var Result<Op, int> input -> Result<Op, int> { return Ok(input?); })

publ func main( {
    var Op original = Op::Push(7);
    var Op alias = original;
    var any erased = original;
    var any fresh = Op::Push(7);
    if original != alias or erased != original or erased == fresh { return "alias"; }
    if Op::Push(7) == original or Op::Halt == Op::Halt { return "fresh"; }
    if Func("Pass", erased) != alias or Func("Pass", fresh) == original { return "dynamic return"; }

    // Two different wrappers can share the very same inner value.
    var Result<Op, int> left = Func("Wrap", original);
    var Result<Op, int> right = Func("Wrap", alias);
    var Result<Op, int> again = Func("Rewrap", left);
    if left == right or left == again or left != Func("Pass", left) { return "wrapper"; }
    var Result<Result<Op, int>, int> outer = Ok(left);
    match outer {
        Ok(inner) => {
            if inner != left { return "inner"; }
            match inner { Ok(x) => { if x != original { return "payload"; } } _ => { return "inner error"; } }
        }
        _ => { return "outer error"; }
    }
    match right { Ok(x) => { if x != original { return "shared payload"; } } _ => { return "right"; } }
    match again { Ok(x) => { if x != original { return "unwrapped"; } } _ => { return "again"; } }
    var Result<Op, int> failed = Err(7);
    if Func("Rewrap", failed) != failed { return "propagated error"; }

    var [Op; 2] ops = [original, original];
    var [any; 1] values = [original];
    if ops[0] == ops[1] or ops[0] == original or values[0] != original { return "array"; }
    var any slots = ops;
    var any previous = slots[0];
    scope { slots[0] = erased; }
    if slots[0] == previous or slots[0] == erased or slots[0] != ops[0] { return "erased store"; }
    var Box a = Box { value: original, raw: original };
    var Box b = Func("Pass", a);
    if a.value == original or b.value == a.value { return "nested copy"; }
    if a.raw != original or b.raw != a.raw { return "erased field"; }
    return "passed";
})
'@)
    $output = & $Compiler run $project --name Identity --exclude Unused 2>&1
    if ($LASTEXITCODE -or @($output)[-1] -cne 'passed') { throw "Variant identity failed. $output" }

    # Only observers compare values. Constructors can precede or follow them,
    # including when the only link is shared storage, not a direct call.
    [IO.File]::WriteAllText($source, @'
enum Op( { Push(int) })
var any Saved;
func Make( -> Op { return Op::Push(7); })
func Erase( { return Op::Push(7); })
func Same(var any a, b -> bool { return a == b; })
func Failure( -> Result<int, int> { return Err(7); })
func Forward( -> Result<Op, int> { return Ok(Op::Push(Func("Failure")?)); })

func Different( -> bool {
    glob Saved;
    return Saved[0] != Saved[1];
})
func Store( -> void {
    glob Saved;
    var [any; 2] pair = [Op::Push(7), Op::Push(7)];
    Saved = pair;
})

publ class Pair(var any first, second; {
    publ func Equal( -> bool { glob first; glob second; return first == second; })
})
func Inspect( -> bool {
    var Op a = Op::Push(7);
    return Func("Pair.Equal", a, a) and not Func("Pair.Equal", a, Op::Push(7));
})

publ func main( {
    var Op one = Func("Make");
    if not Func("Same", one, one) or Func("Same", one, Func("Make")) { return "call"; }
    if Func("Same", Func("Erase"), Func("Erase")) { return "untyped return"; }
    var Result<Op, int> failed = Func("Forward");
    if not Func("Same", failed, failed) or Func("Same", failed, Func("Forward")) { return "propagation"; }
    Func("Store");
    if not Func("Different") { return "shared global"; }
    if not Func("Inspect") { return "class"; }
    return "passed";
})
'@)
    $output = & $Compiler run $project --name SharedIdentity --exclude Unused 2>&1
    if ($LASTEXITCODE -or @($output)[-1] -cne 'passed') { throw "Shared variant identity failed. $output" }
} finally {
    [IO.File]::WriteAllText($source, $program)
}
'Variant payloads, scopes, storage, native ABI and identity checks passed.'
