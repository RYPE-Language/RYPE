param([string]$Compiler = "$PSScriptRoot\..\..\target\release\rype.exe")

$ErrorActionPreference = 'Stop'
$Compiler = (Resolve-Path -LiteralPath $Compiler).Path
$project = Join-Path $PSScriptRoot 'target\imports'
$bin = Join-Path $project 'target\release'
New-Item -ItemType Directory -Force -Path $bin, "$project\src" | Out-Null
$saved = @($env:PATH, $env:INCLUDE, $env:LIB)
try {
    $envFile = "$PSScriptRoot\..\..\target\msvc.env"
    if (Test-Path -LiteralPath $envFile) {
        foreach ($line in Get-Content -Encoding UTF8 -LiteralPath $envFile) {
            if ($line -match '^(PATH|INCLUDE|LIB)=(.*)$') {
                [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2])
            }
        }
    }
    & cl.exe /nologo /std:c17 /O2 /LD "$PSScriptRoot\import-test.c" "/Fo$bin\Fixture.obj" "/Fe$bin\Fixture.dll"
    if ($LASTEXITCODE) { throw 'Import fixture build failed' }
} finally {
    $env:PATH, $env:INCLUDE, $env:LIB = $saved
}
@'
[RYPE]
Project = "Imports"
Version = "0.1.0"
'@ | Set-Content -LiteralPath "$project\RYPE.toml" -Encoding ASCII
@'
extern func State( -> ptr) from "Fixture.dll";
extern func Set(var ptr p, var u64 value -> void) from "Fixture.dll";
extern func Read(var ptr p -> u64) from "Fixture.dll";
extern func InvalidBool( -> bool) from "Fixture.dll";
extern func CopyText(var string s, var buffer out -> i32) from "Fixture.dll";
extern func Missing( -> i32) from "Fixture.dll";
extern func MissingLib( -> i32) from "MissingRypeFixture.dll";
extern func Abs(var i32 x -> i32) from "c" as "abs";
extern func sqrt(var f64 x -> f64) from "m";
'@ | Set-Content -LiteralPath "$project\src\Api.ryp" -Encoding ASCII
$program = @'
using Imports.Api::true;
publ func main( {
    if Func("Abs", 2147483648) != NILE { return "overflow"; }
    if Func("Missing") != NILE or Func("MissingLib") != NILE { return "missing export"; }
    if Func("InvalidBool") != NILE { return "invalid bool"; }
    var any p = Func("State");
    var u64 value = 18446744073709551615;
    Func("Set", p, value);
    if Func("Read", p) != value { return "pointer or u64"; }
    var any buf = Func("alloc", 2);
    if Func("CopyText", Func("slice", "aBCd", 1, 3), buf) != 2 { return "view"; }
    if buf[0] != 66 or buf[1] != 67 { return "mutable bytes"; }
    Func("free", buf);
    if Func("CopyText", "x", buf) != NILE { return "freed buffer"; }
    return Func("sqrt", Func("Abs", -1764));
})
'@
$program | Set-Content -LiteralPath "$project\src\main.ryp" -Encoding ASCII
& $Compiler compile $project --name Verify --exclude Unused
if ($LASTEXITCODE) { throw 'RYPE import build failed' }
$output = & "$bin\Verify.exe"
if ($LASTEXITCODE -or "$output" -cne '42') { throw "Native imports failed ($output)" }

$invalid = @(
    @('extern func Foo( -> void) from "../library";', 'without a path'),
    @('extern func Foo( -> void) from "c" as "bad-name";', 'native symbol name'),
    @('extern func Foo(var i32 a, a -> i32) from "c";', 'duplicate extern parameter'),
    @('extern func Foo( -> string) from "c";', 'unsupported native type'),
    @('extern func Foo( -> i32) from "c";', 'expects 0 argument')
)
try {
    foreach ($case in $invalid) {
        $case[0] + ' publ func main( { return Func("Foo", 1); })' |
            Set-Content -LiteralPath "$project\src\main.ryp" -Encoding ASCII
        $message = & $Compiler check $project 2>&1
        if (!$LASTEXITCODE -or "$message" -notlike "*$($case[1])*") {
            throw "Expected $($case[1]) for $($case[0]), got $message"
        }
    }
} finally {
    $program | Set-Content -LiteralPath "$project\src\main.ryp" -Encoding ASCII
}
'Native imports passed for C calls, checked conversions, borrowed views and invalid declarations.'
