param([string]$Compiler = "$PSScriptRoot\..\..\target\release\rype.exe")

$ErrorActionPreference = 'Stop'
$Compiler = (Resolve-Path -LiteralPath $Compiler).Path
$saved = @($env:PATH, $env:INCLUDE, $env:LIB)
Push-Location -LiteralPath $PSScriptRoot
try {
    & $Compiler compile . --lib --name AbiBench --exclude Unused
    if ($LASTEXITCODE) { throw 'RYPE library build failed' }

    if (Test-Path -LiteralPath '..\..\target\msvc.env') {
        foreach ($line in Get-Content -Encoding UTF8 -LiteralPath '..\..\target\msvc.env') {
            if ($line -match '^(PATH|INCLUDE|LIB)=(.*)$') {
                [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2])
            }
        }
    }
    & cl.exe /nologo /O2 /std:c17 /W4 /LD native.c /Fo:target\native.obj /Fe:target\native.dll /link /IMPLIB:target\native.lib
    if ($LASTEXITCODE) { throw 'C library build failed' }
    & cl.exe /nologo /O2 /std:c17 /W4 bench.c /Fo:target\bench.obj /Fe:target\bench.exe
    if ($LASTEXITCODE) { throw 'C host build failed' }

    & .\target\bench.exe "$PSScriptRoot\target\release\AbiBench.dll" "$PSScriptRoot\target\native.dll"
    if ($LASTEXITCODE) { throw 'ABI benchmark failed' }
} finally {
    $env:PATH, $env:INCLUDE, $env:LIB = $saved
    Pop-Location
}
