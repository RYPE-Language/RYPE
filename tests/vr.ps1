param(
    [string]$Compiler = "$PSScriptRoot\..\target\release\rype.exe",
    [string]$OpenXRInclude = "$PSScriptRoot\..\target\openxr-sdk\include",
    [switch]$WithAndroid
)

$ErrorActionPreference = 'Stop'
if (!(Test-Path -LiteralPath "$OpenXRInclude\openxr\openxr.h" -PathType Leaf)) {
    throw 'Pass -OpenXRInclude with the OpenXR SDK include directory containing openxr\openxr.h.'
}
$root = (Resolve-Path -LiteralPath "$PSScriptRoot\..").Path
$project = "$root\Examples\VR"
$bin = "$project\target\release"
& $Compiler compile $project --lib --name RypeVR --exclude Unused
if ($LASTEXITCODE) { throw 'VR example build failed' }

$previous = @($env:PATH, $env:INCLUDE, $env:LIB)
try {
    if (Test-Path -LiteralPath "$root\target\msvc.env") {
        foreach ($line in Get-Content -Encoding UTF8 -LiteralPath "$root\target\msvc.env") {
            if ($line -match '^(PATH|INCLUDE|LIB)=(.*)$') {
                [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2])
            }
        }
    }
    $includes = @("/I$OpenXRInclude", "/I$root\src\vr", "/I$project\src", "/I$bin")
    $sources = @("$PSScriptRoot\vr.c", "$PSScriptRoot\vr-actions.c", "$project\src\host.c")
    & cl.exe /nologo /std:c17 /O2 /W4 @includes @sources "$bin\RypeVR.lib" "/Fo$bin\" "/Fe$bin\vr-test.exe"
    if ($LASTEXITCODE) { throw 'VR host build failed' }
    & "$bin\vr-test.exe"
    if ($LASTEXITCODE) { throw 'OpenXR input checks failed' }
} finally {
    $env:PATH, $env:INCLUDE, $env:LIB = $previous
}

if ($WithAndroid) {
    $library = & $Compiler compile $project --target android-arm64 --name libRypeVR --exclude Unused
    if ($LASTEXITCODE) { throw 'VR Android library build failed' }
    $bin = Split-Path -Parent $library
    $ndk = if ($env:ANDROID_NDK_HOME) { $env:ANDROID_NDK_HOME } else { $env:ANDROID_NDK_ROOT }
    $tools = "$ndk\toolchains\llvm\prebuilt\windows-x86_64\bin"
    & "$tools\clang.exe" -target aarch64-linux-android26 -std=c17 -Wall -Wextra -Werror -fPIC -O2 `
        "-I$OpenXRInclude" "-I$root\src\vr" "-I$bin" -c "$project\src\host.c" -o "$bin\host.o"
    if ($LASTEXITCODE) { throw 'VR Android host compilation failed' }
    $elf = & "$tools\llvm-readelf.exe" -h -d -l --dyn-syms $library
    if ($LASTEXITCODE -or !($elf -match 'Machine:\s+AArch64') -or
        !($elf -match 'SONAME.*libRypeVR\.so') -or !($elf -match 'GLOBAL.*rype_native_GrabMask') -or
        ($elf -match '^\s*LOAD\s' -notmatch '0x4000\s*$')) {
        throw 'Unexpected Android library architecture, export, name or segment alignment'
    }
    'Android ARM64 library, native symbol, 16 KB alignment and OpenXR host compilation passed.'
}
