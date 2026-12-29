<#
.SYNOPSIS
    Package an existing release compiler as a per-user Windows installer.
.EXAMPLE
    .\installer\windows\build.ps1 -FetchSDL
.EXAMPLE
    .\installer\windows\build.ps1 -Arch arm64 -RebuildArm64
#>
param(
    [ValidateSet('x86_64', 'arm64')][string]$Arch = 'x86_64',
    [switch]$FetchSDL,
    [switch]$RebuildArm64
)
$ErrorActionPreference = 'Stop'
if ($env:OS -ne 'Windows_NT') { throw 'Build the Windows installer on Windows.' }
$root = (Resolve-Path -LiteralPath "$PSScriptRoot\..\..").Path
$work = "$root\target\setup-build\$Arch"
$out = "$root\target\installers"
$name = "RYPE-Setup-windows-$Arch.exe"
$csc = "$env:SystemRoot\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
[void][IO.Directory]::CreateDirectory($work)
[void][IO.Directory]::CreateDirectory($out)
. "$root\editor\windows\RypeIcon.ps1"
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$compiler = "$root\target\release\rype.exe"
$platform = @('/platform:x64')
$machine = 0x8664
$sdlArch = 'x64'
if ($Arch -eq 'arm64') {
    $platform = @('/platform:anycpu', '/define:ARM64')
    $machine = 0xaa64
    $sdlArch = 'arm64'
    $compiler = "$root\target\setup-arm64\rype.exe"
    if ($RebuildArm64 -or !(Test-Path -LiteralPath $compiler)) {
        [void][IO.Directory]::CreateDirectory((Split-Path -Parent $compiler))
        $zig = $env:RYPE_ZIG
        if (!$zig) {
            $zig = "$env:LOCALAPPDATA\RYPE\toolchains\zig-x86_64-windows-0.14.1\zig.exe"
            if (!(Test-Path -LiteralPath $zig)) { $zig = (Get-Command zig.exe -CommandType Application).Source }
        }
        & $zig cc -target aarch64-windows-gnu -std=c17 -DRYPE_COMPILER -O2 -s "-I$root\bootstrap" -municode "$root\target\release\rype.c" -o $compiler
        if ($LASTEXITCODE) { throw 'ARM64 compiler build failed. Build the Windows x64 release compiler first.' }
    }
}
if (!(Test-Path -LiteralPath $compiler -PathType Leaf)) { throw 'Build RYPE with the C bootstrap before packaging.' }
$helper = Join-Path (Split-Path -Parent $compiler) 'rype-package.exe'
if (!(Test-Path -LiteralPath $helper -PathType Leaf)) { throw 'Build the package helper with installer/build-packages.ps1 first.' }
$reader = [IO.BinaryReader]::new([IO.File]::OpenRead($compiler))
try {
    $reader.BaseStream.Position = 0x3c
    $reader.BaseStream.Position = $reader.ReadUInt32()
    if ($reader.ReadUInt32() -ne 0x4550 -or $reader.ReadUInt16() -ne $machine) {
        throw "Expected a $Arch compiler in $compiler"
    }
} finally { $reader.Dispose() }

# Read only the official binary and license from the pinned archive. Never
# package a machine's compiler environment, cached objects or loose SDL DLLs.
$sdl = "$root\target\gamepad-sdl3\sdl3.zip"
$sha256 = '8E2ABF2C6A0D91593B1CC9AF6DA5368F916DA7FC8DEFAE1BB1921247BA30954B'
if (!(Test-Path -LiteralPath $sdl -PathType Leaf)) {
    if (!$FetchSDL) { throw "Missing $sdl. Run build.ps1 -FetchSDL to download the official SDL3 development archive." }
    [void][IO.Directory]::CreateDirectory((Split-Path -Parent $sdl))
    $url = 'https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-devel-3.4.22-VC.zip'
    Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile "$work\download.zip"
    if ((Get-FileHash -LiteralPath "$work\download.zip").Hash -ne $sha256) { throw 'Downloaded SDL archive failed verification.' }
    Copy-Item -LiteralPath "$work\download.zip" -Destination $sdl
}
$inputs = @(
    'bootstrap/BootStrap.c', 'src/gamepad/controller.ryp', 'src/gamepad/discover.h',
    'src/vr/openxr.ryp', 'src/vr/actions.h', 'src/vr/rype_openxr.h',
    'CLI.md', 'SYNTAX.md', 'LICENSE', 'docs/VR.md', 'docs/GAMEPAD.md', 'docs/PACKAGES.md',
    'installer/README.md', 'installer/unix/README.md',
    'Examples/Gamepad/RYPE.toml', 'Examples/Gamepad/src/main.ryp'
)
$archiveFile = [IO.File]::OpenRead($sdl)
try {
    if ((Get-FileHash -InputStream $archiveFile).Hash -ne $sha256) { throw 'SDL archive failed verification.' }
    $archiveFile.Position = 0
    $archive = [IO.Compression.ZipArchive]::new($archiveFile, [IO.Compression.ZipArchiveMode]::Read)
    $payload = [IO.Compression.ZipArchive]::new([IO.File]::Create("$work\payload.zip"), [IO.Compression.ZipArchiveMode]::Create)
    try {
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($payload, $compiler, 'bin/rype.exe')
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($payload, $helper, 'bin/rype-package.exe')
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($payload, "$root\target\package-tools\GO-LICENSE.txt", 'docs/GO-LICENSE.txt')
        foreach ($path in $inputs) {
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($payload, (Join-Path $root $path), $path)
        }
        $files = [ordered]@{ 'SDL3.dll' = "lib/$sdlArch/SDL3.dll"; 'SDL3-LICENSE.txt' = 'LICENSE.txt' }
        foreach ($item in $files.GetEnumerator()) {
            $source = $archive.GetEntry("SDL3-3.4.22/$($item.Value)").Open()
            $destination = $payload.CreateEntry("runtime/$($item.Key)").Open()
            try { $source.CopyTo($destination) } finally { $destination.Dispose(); $source.Dispose() }
        }
    } finally { $payload.Dispose(); $archive.Dispose() }
} finally { $archiveFile.Dispose() }

$manifest = Get-Content -Raw -Encoding UTF8 -LiteralPath "$root\RYPE.toml"
if ($manifest -notmatch '(?m)^Project\s*=\s*"([\w .-]+)"') { throw 'Missing RYPE project name.' }
$product = $Matches[1]
if ($manifest -notmatch '(?m)^Version\s*=\s*"(\d+\.\d+\.\d+\.\d+)"') { throw 'Expected a four-part RYPE version.' }
$version = $Matches[1]
@"
using System.Reflection;
[assembly: AssemblyTitle("$product Setup")]
[assembly: AssemblyProduct("$product")]
[assembly: AssemblyVersion("$version")]
[assembly: AssemblyFileVersion("$version")]
"@ | Set-Content -Encoding UTF8 -LiteralPath "$work\AssemblyInfo.cs"
New-RypeIcon "$root\RYPE.png" "$work\RYPE.ico"
Copy-Item -LiteralPath "$root\RYPE.png" -Destination "$work\RYPE.png"
$sources = 'Setup.cs','Installer.cs','Toolchain.cs','UserPath.cs' | ForEach-Object { Join-Path $PSScriptRoot $_ }
$refs = 'System.IO.Compression','System.IO.Compression.FileSystem','System.Drawing','System.Windows.Forms' | ForEach-Object { "/reference:$_.dll" }
Push-Location -LiteralPath $work
try {
    & $csc /nologo /langversion:5 /target:winexe /optimize+ @platform @refs "/out:$name" "/win32manifest:$PSScriptRoot\app.manifest" /win32icon:RYPE.ico '/resource:RYPE.png,RYPE.png' '/resource:payload.zip,payload.zip' AssemblyInfo.cs @sources
    if ($LASTEXITCODE) { throw "Failed to build $name" }
    Copy-Item -LiteralPath $name -Destination "$out\$name"
    Write-Output "$out\$name"
} finally { Pop-Location }
