param([string]$LuaHome = (Split-Path -Parent (Get-Command lua.exe).Source))

$ErrorActionPreference = 'Stop'
$LuaHome = (Resolve-Path -LiteralPath $LuaHome).Path
$saved = @($env:PATH, $env:INCLUDE, $env:LIB)
Push-Location -LiteralPath $PSScriptRoot
try {
    if (Test-Path -LiteralPath '..\..\target\msvc.env') {
        foreach ($line in Get-Content -Encoding UTF8 -LiteralPath '..\..\target\msvc.env') {
            if ($line -match '^(PATH|INCLUDE|LIB)=(.*)$') {
                [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2])
            }
        }
    }
    New-Item -ItemType Directory -Force -Path target | Out-Null
    & cl.exe /nologo /std:c17 /utf-8 /O2 /W4 /LD /DLUA_BUILD_AS_DLL "/I$LuaHome\include" adapter.c "$LuaHome\lib\lua55.lib" /Fotarget\adapter.obj /Fetarget\rype.dll /link /IMPLIB:target\rype.lib
    if ($LASTEXITCODE) { throw 'Could not build target/rype.dll' }
} finally {
    $env:PATH, $env:INCLUDE, $env:LIB = $saved
    Pop-Location
}
