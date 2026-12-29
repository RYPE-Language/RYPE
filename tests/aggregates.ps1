param([string] $Compiler = "$PSScriptRoot/../target/release/rype.exe")
$ErrorActionPreference = 'Stop'
$project = Join-Path $PSScriptRoot '../target/tests/aggregates'
$src = Join-Path $project 'src'
[void](New-Item -ItemType Directory -Path $src -Force)
[IO.File]::WriteAllText("$project/RYPE.toml", "[RYPE]`nProject = `"Aggregates`"`nVersion = `"0.1.0`"`n")

$program = @'
// Forward references must assign the same record ID here and at declaration.
func Reset(var &mut [Line; 3] lines {
    *lines[0].point.x = 7;
})
struct Drawing( { var [Line; 3] lines; })
struct Line( { var Point point; var any note; })
struct Point( { var i32 x; })
struct Other( { var Point point; var any note; })

func Load( -> [Result<Point, string>; 2] {
    scope {
        return [Ok(Point { x: 42 }), Err(Func("cat", "bad", " slot"))];
    }
})

publ func main( {
    var Point p = Point { x: 10 };
    var Line line = Line { point: p };
    line.note = line;
    var Line copy = line;
    copy.point.x = 20;
    p.x = -1;
    if line.point.x != 10 { return "nested copy"; }

    var Drawing drawing = Drawing { lines: [line, line, copy] };
    var [Line; 3] lines = drawing.lines;
    drawing.lines[0].point.x = 30;
    if lines[0].point.x != 30 or lines[1].point.x != 10 or line.point.x != 10 { return "literal"; }
    Func("Reset", &mut lines);
    if drawing.lines[0].point.x != 7 { return "reference"; }
    lines[2] = line;
    lines[2].point = Point { x: 9 };
    if line.point.x != 10 { return "slot write"; }

    Func("copy", lines, 1, lines, 0, 2);
    lines[0].point.x = 4;
    if lines[1].point.x != 7 or lines[2].point.x != 10 { return "overlap"; }
    Func("fill", lines, copy);
    lines[2].point.x = 1;
    if lines[0].point.x != 20 or lines[1].point.x != 20 or copy.point.x != 20 { return "fill"; }

    var any alias = lines;
    var Other other = Other { point: Point { x: 3 } };
    alias[1] = other;
    var [Other; 3] invalid = alias;
    if invalid != NILE or Func("fill", alias, other) != NILE { return "wrong record"; }
    if lines[1].point.x != 20 { return "invalid write"; }
    lines[3].point.x = 11;
    if lines[3].point.x != NILE { return "bounds"; }
    scope {
        lines[0] = Line { point: Point { x: 5 } };
        Func("copy", lines, 1, lines, 0, 1);
    }
    lines[0].point.x = 6;
    if lines[1].point.x != 5 { return "retained copy"; }
    Func("free", alias);
    if drawing.lines[0].point.x != NILE { return "stale handle"; }
    match Func("Load")[0] {
        Ok(value) => { if value.x != 42 { return "result payload"; } }
        Err(message) => { return message; }
    }
    return "passed";
})
'@
[IO.File]::WriteAllText("$src/main.ryp", $program)
$output = & $Compiler run $project --exclude Unused 2>&1
if ($LASTEXITCODE -or @($output)[-1] -ne 'passed') { throw "Aggregate checks failed. $output" }

function Test-AggregateDiagnostic([string] $code, [string] $message) {
    [IO.File]::WriteAllText("$src/main.ryp", $code)
    $output = & $Compiler check $project 2>&1
    if (!$LASTEXITCODE -or "$output" -notlike "*$message*") { throw "Expected $message. $output" }
}
Test-AggregateDiagnostic 'struct Bad( { var &i32 field; }) publ func main( { })' 'references cannot be stored'
Test-AggregateDiagnostic 'publ func main( { var [&i32; 2] items; })' 'array element type'
Test-AggregateDiagnostic 'publ func main( { var [Missing; 2] items; })' 'known type'
Test-AggregateDiagnostic 'struct A( { var int n; }) publ func main( { var [A; 1] items; return items[0].x; })' 'unknown field'
Test-AggregateDiagnostic 'struct A( { var int n; }) publ func main( { var [A; 1] items; items[0].n[0] = 1; })' 'indexing requires'
Test-AggregateDiagnostic 'enum E( { A }) publ func main( { var E e = E::A; return e.A; })' 'use match'
'Nested records, shared arrays, record copies and aggregate diagnostics passed.'
