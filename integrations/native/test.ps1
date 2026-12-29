param([string]$Compiler = "$PSScriptRoot\..\..\target\release\rype.exe", [string]$Zig)

$ErrorActionPreference = 'Stop'
$Compiler = (Resolve-Path -LiteralPath $Compiler).Path
$saved = @($env:PATH, $env:INCLUDE, $env:LIB)
Push-Location -LiteralPath $PSScriptRoot
try {
    & $Compiler compile . --lib --name Native --exclude Unused
    if ($LASTEXITCODE) { throw 'Native library build failed' }
    if (Test-Path -LiteralPath '..\..\target\msvc.env') {
        foreach ($line in Get-Content -Encoding UTF8 -LiteralPath '..\..\target\msvc.env') {
            if ($line -match '^(PATH|INCLUDE|LIB)=(.*)$') {
                [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2])
            }
        }
    }
    & cl.exe /nologo /std:c17 /W4 /O2 /Itarget\release example.c /Fotarget\example.obj /Fetarget\release\example.exe target\release\Native.lib
    if ($LASTEXITCODE) { throw 'C host build failed' }
    & .\target\release\example.exe
    if ($LASTEXITCODE) { throw "Native integration test failed ($LASTEXITCODE)" }
    if ($Zig) {
        & $Zig cc -std=c23 -O2 -DRYPE_STATIC -I..\..\bootstrap -Itarget\release example.c target\release\Native.c -o target\c23.exe
        if ($LASTEXITCODE) { throw 'Embedded C23 host build failed' }
        & .\target\c23.exe
        if ($LASTEXITCODE) { throw "Embedded C23 host test failed ($LASTEXITCODE)" }
    }
} finally {
    $env:PATH, $env:INCLUDE, $env:LIB = $saved
    Pop-Location
}
