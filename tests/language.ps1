param([string]$Compiler = "$PSScriptRoot\..\target\release\rype.exe")

$ErrorActionPreference = 'Stop'
$project = Join-Path $PSScriptRoot '..\target\tests\language'
[void](New-Item -ItemType Directory -Force -Path "$project\src")
[IO.File]::WriteAllText("$project\RYPE.toml", @'
[RYPE]
Project = "Language"
Version = "0.1.0"
'@)

$source = "$project\src\main.ryp"
$program = @'
using Language.decode::true;

func Change(var &mut int a -> void { *a = *a + 1; })
func Sum(var &int a, b -> int { return *a + *b; })
func Narrow(var int n -> u8 { return n; })
func Wide( -> u64 { return 18446744073709551615; })
func Numbers( -> [int; 2] { return [20, 22]; })
func Format(var int n -> Result<string, Issue> {
    scope {
        scope {
            var int x = Func("Read", n)?;
            return Ok(Func("cat", "answer=", x));
        }
    }
})
func Take(var Result<int, string> value -> int {
    match value {
        Ok(n) => { return n; },
        Err(_) => { return -1; }
    }
})
func Negate(var int n -> Result<int, Issue> {
    Func("Read", n)?;
    return Ok(-Func("Read", n)?);
})
class WithArgument(var int bias; {
    publ func Use(var Result<int, string> input -> int {
        glob bias;
        return Func("Take", input) + bias;
    })
})
func Value(var Op op -> int {
    match op {
        Op::Count(n) => { return n; }
        Stop => { return 99; }
        NILE => { return -1; }
    }
})
class Converter( {
    publ func Positive(var i32 n -> bool {
        if n == 0 { return false; }
        else if n > 0 { return true; }
        else { return false; }
    })
})
publ func main( -> string {
    var [Op; 2] ops = [Op::Count(42), Op::Stop];
    var Op none;
    if Func("Value", none) != -1 or Func("Value", ops[0]) != 42 { return "variant"; }
    if Func("Value", ops[1]) != 99 { return "unit variant"; }
    var [Result<int, string>; 2] results = [Ok(21), Err("bad")];
    if Func("Take", results[0]) != 21 or Func("Take", results[1]) != -1 { return "result array"; }
    if Func("Take", Result::Ok(9)) != 9 { return "context"; }
    if Func("WithArgument.Use", 1, Ok(41)) != 42 { return "method argument"; }
    match Func("Negate", 42) {
        Ok(negative) => { if negative != -42 { return "postfix precedence"; } }
        Err(_) => { return "propagation"; }
    }
    var Result<int, Result<int, string>> nested = Err(Ok(11));
    match nested {
        Err(inner) => { if Func("Take", inner) != 11 { return "nested"; } }
        _ => { return "wildcard"; }
    }
    match Func("Format", -7) {
        Err(issue) => { if issue.message != "negative -7" { return "escape"; } }
        Ok(_) => { return "expected failure"; }
    }
    if Func("Wide") != 0xffffffffffffffff or Func("Narrow", 256) != NILE { return "width"; }
    if not Func("Converter.Positive", 1) or Func("Converter.Positive", -1) { return "typed method"; }
    var int n = Func("Numbers")[0];
    if true {
        var &mut int p = &mut n;
        Func("Change", p);
        if true {
            var &mut int q = p;
            *q = *q + 1;
        }
        *p = *p - 1;
        if true { var int n = 0; n = n + 1; }
    }
    if Func("Sum", &n, &n) != 42 { return "shared"; }
    Func("Change", &mut n);
    n = n + 20;
    var int i = 0;
    var int count = 0;
    while i < 3 {
        i = i + 1;
        var int j = 0;
        while true {
            j = j + 1;
            scope {
                if j == 1 { continue; }
                if j == 4 { break; }
                count = count + 1;
            }
        }
    }
    if count != 6 { return "loop"; }
    match Func("Format", n) {
        Ok(text) => { return text; }
        Err(_) => { return "unexpected error"; }
    }
})
'@
[IO.File]::WriteAllText("$project\src\decode.ryp", @'
publ enum Op( { Count(int), Stop })
publ struct Issue( { var string message; })
publ func Read(var int n -> Result<int, Issue> {
    if n < 0 { return Err(Issue { message: Func("cat", "negative ", n) }); }
    return Ok(n);
})
'@)
[IO.File]::WriteAllText($source, $program)
foreach ($mode in @('release', 'debug')) {
    $options = @('--exclude','Unused')
    if ($mode -eq 'debug') { $options += '--debug' }
    $output = & $Compiler run $project @options 2>&1
    if ($LASTEXITCODE -or @($output)[-1] -cne 'answer=42') { throw "Unexpected $mode output. $output" }
}

$checked = 0
function Test-LanguageError([string]$code, [string]$message) {
    [IO.File]::WriteAllText($source, $code)
    $diagnostics = & $Compiler check $project 2>&1
    if (!$LASTEXITCODE -or "$diagnostics" -notmatch 'main\.ryp:\d+:\d+:' -or !"$diagnostics".Contains($message)) {
        throw "For $code expected '$message'. Received '$diagnostics'."
    }
    $script:checked++
}
Test-LanguageError 'publ func main( -> int { return "text"; })' 'expected int, found string'
Test-LanguageError 'publ func main( -> int { return Func("Str"); }) func Str( -> string { return "x"; })' 'expected int, found string'
Test-LanguageError 'publ func main( -> int { if true { return 42; } })' 'not every path'
Test-LanguageError 'publ func main( -> void { return 0; })' 'return does not match'
Test-LanguageError 'publ func main( -> bool { return; })' 'return does not match'
Test-LanguageError 'publ func main( -> &int { })' 'references cannot be returned'
Test-LanguageError 'publ func main( { break; })' 'requires an enclosing while'
Test-LanguageError 'publ func main( { continue; })' 'requires an enclosing while'
Test-LanguageError 'enum Bad( { A, A }) publ func main( { })' 'duplicate or reserved'
Test-LanguageError 'struct uint32( { var int x; }) publ func main( { })' 'reserved type'
Test-LanguageError 'enum str32( { A }) publ func main( { })' 'reserved type'
Test-LanguageError 'enum Bad( { A(&int) }) publ func main( { })' 'references cannot be stored'
Test-LanguageError 'publ func main( { var Op a; })' 'missing import'
$prefix = 'using Language.decode::true; publ func main( { var Op op = Op::Stop; '
Test-LanguageError ($prefix + 'match op { Stop => { } } })') 'missing Count'
Test-LanguageError ($prefix + 'match op { Stop => { } Stop => { } } })') 'duplicate match arm'
Test-LanguageError ($prefix + 'match op { _ => { } Stop => { } } })') 'wildcard must be the last'
Test-LanguageError ($prefix + 'match op { Other::Stop => { } } })') 'different enum'
Test-LanguageError ($prefix + 'return Op::Missing; })') 'unknown variant'
Test-LanguageError ($prefix + 'return Op::Count("bad"); })') 'expected int, found string'
Test-LanguageError ($prefix + 'return op.Stop; })') 'use match'
Test-LanguageError ($prefix + 'match op { Count(x) => { } _ => { } } return x; })') 'undefined variable'
Test-LanguageError 'publ func main( -> Result<int,string> { return Err(42); })' 'expected string, found int'
Test-LanguageError 'publ func main( { return Ok(1); })' 'typed Result context'
Test-LanguageError 'publ func main( -> int { return 42?; })' '? requires a Result'
Test-LanguageError 'publ func main( -> Result<int,int> { var Result<int,string> v = Ok(0); return Ok(v?); })' 'matching error types'

$borrow = 'func Two(var &mut int a, b { }) publ func main( { var int n = 1; '
Test-LanguageError ($borrow + 'Func("Two", &mut n, &mut n); })') 'already mutably borrowed'
Test-LanguageError ($borrow + 'var &mut int a = &mut n; Func("Two", a, a); })') 'already mutably borrowed'
Test-LanguageError ($borrow + 'var &mut int a = &mut n; return n; })') 'already mutably borrowed'
Test-LanguageError ($borrow + 'var &mut int a = &mut n; if true { n = 7; } })') 'already mutably borrowed'
Test-LanguageError ($borrow + 'var &int a = &n; n = 7; })') 'shared binding'
Test-LanguageError ($borrow + 'var &int a = &n; var &mut int b = &mut n; })') 'shared binding'
Test-LanguageError ($borrow + 'var &mut int p = &mut n; var &mut int q = p; *p = 4; })') 'already mutably borrowed'
Test-LanguageError 'func F(var &mut int a, var int b { }) publ func main( { var int n = 1; Func("F", &mut n, n); })' 'already mutably borrowed'
$container = 'publ func main( { var [u8; 1] x = [1]; var &[u8; 1] y = &x; '
Test-LanguageError ($container + 'Func("fill", x, 9); })') 'shared binding'
Test-LanguageError ($container + 'Func("free", *y); })') 'requires &mut'
Test-LanguageError ('extern func Replace(var buffer a -> void) from "test.dll"; ' + $container + 'Func("Replace", x); })') 'shared binding'
[IO.File]::WriteAllText($source, $program)
"Release and debug integration checks and $checked compiler diagnostics passed."
