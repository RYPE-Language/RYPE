param([string]$Library = "$PSScriptRoot\..\example\target\release\Example.dll")

$ErrorActionPreference = 'Stop'
$dll = Get-Item -LiteralPath $Library
if ($dll.Extension -ne '.dll' -or $dll.Name -eq 'Rype.zc.dll') {
    throw 'Pass a RYPE DLL with a name distinct from Rype.zc.dll.'
}
$import = Get-Item -LiteralPath ([IO.Path]::ChangeExtension($dll.FullName, '.lib'))
$bin = Split-Path -Parent (Get-Command zsharp.exe).Source
$include = Join-Path $bin 'interop\include'
if (!(Test-Path -LiteralPath "$include\zsharp_c.h")) {
    throw "Missing zsharp_c.h in $include. Install the Z# desktop C interop SDK."
}

# Use the active x64 tools or the environment captured by the RYPE bootstrap.
$saved = @{}
Push-Location -LiteralPath $PSScriptRoot
try {
    if (!(Get-Command cl.exe -ErrorAction SilentlyContinue)) {
        foreach ($line in (Get-Content -LiteralPath '..\..\target\msvc.env' -Encoding UTF8)) {
            if ($line -match '^(PATH|LIB|INCLUDE)=(.*)$') {
                $saved[$Matches[1]] = [Environment]::GetEnvironmentVariable($Matches[1])
                [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2])
            }
        }
    }
    [void](New-Item -ItemType Directory -Path target -Force)
    & cl.exe /nologo /std:c17 /O2 /W4 /utf-8 /LD "/I$include" /I..\c C\Rype.c /Fotarget\Rype.obj /Fetarget\Rype.zc.dll /link $import.FullName /IMPLIB:target\Rype.lib
    if ($LASTEXITCODE -ne 0) { throw 'Building the Z# C module failed.' }
    if ($dll.DirectoryName -ne (Resolve-Path -LiteralPath C).Path) {
        Copy-Item -LiteralPath $dll.FullName -Destination C
    }
    Copy-Item -LiteralPath target\Rype.zc.dll -Destination C
    Write-Output "Linked C\Rype.zc.dll to $($dll.Name)"
} finally {
    foreach ($key in $saved.Keys) { [Environment]::SetEnvironmentVariable($key, $saved[$key]) }
    Pop-Location
}
