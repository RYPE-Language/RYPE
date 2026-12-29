param([string]$Compiler = "$PSScriptRoot\..\target\release\rype.exe")

$ErrorActionPreference = 'Stop'
$base = (Resolve-Path "$PSScriptRoot\..").Path + '\target\tests\devices'
$app = "$base\app"
$lib = "$base\input"
[void](New-Item -ItemType Directory -Force "$app\src\gamepad", "$app\src\vr", "$lib\src")

# A regular project can use the same folder names as the compiler.
[IO.File]::WriteAllText("$app\src\gamepad\local.ryp", 'func LocalPad( -> int { return 20; })')
[IO.File]::WriteAllText("$app\src\vr\local.ryp", 'func LocalVR( -> int { return 22; })')
$manifest = @'
[RYPE]
Project = "Example"
Version = "1"
[dependencies]
'@
$source = @'
using Example.gamepad.local::true;
using Example.vr.local::true;
publ func main( { return Func("LocalPad") + Func("LocalVR"); })
'@
[IO.File]::WriteAllText("$app\RYPE.toml", $manifest)
[IO.File]::WriteAllText("$app\src\main.ryp", $source)
$output = & $Compiler run $app --exclude Unused
if ($LASTEXITCODE -or $output -ne '42') { throw "User source folders were skipped. $output" }

function Assert-DeviceError([string]$Match) {
    $message = & $Compiler check $app 2>&1
    if (!$LASTEXITCODE -or "$message" -notmatch $Match) { throw "Expected $Match. Got $message" }
}
[IO.File]::WriteAllText("$app\RYPE.toml", $manifest + [Environment]::NewLine + 'Input = "rype:unknown"')
Assert-DeviceError 'unknown bundled'
[IO.File]::WriteAllText("$app\RYPE.toml", $manifest + [Environment]::NewLine + @'
Input = "rype:vr"
Input = "rype:gamepad"
'@)
Assert-DeviceError 'duplicate dependency'

$devices = @'
[dependencies]
VR = "rype:vr"
Controller = "rype:gamepad"
'@
[IO.File]::WriteAllText("$app\RYPE.toml", $manifest.Replace('[dependencies]', $devices))
[IO.File]::WriteAllText("$app\src\main.ryp", @'
using RYPE.gamepad.controller::false;
using RYPE.vr.openxr::false;
publ func main( { return 42; })
'@)
$file = & $Compiler emit-c $app
if ($LASTEXITCODE -or (Select-String -LiteralPath $file -Pattern 'SDL3|discover\.h|XrTimeNs')) {
    throw 'Disabled device code was retained'
}
[IO.File]::WriteAllText("$app\src\main.ryp", 'using RYPE.vr.openxr::false; publ func main( { return Func("XrValid", NILE); })')
Assert-DeviceError 'unknown function|missing import'

# Two paths to each package should still produce a single copy. This program
# deliberately reads only constants, so startup never opens a device.
[IO.File]::WriteAllText("$lib\RYPE.toml", @'
[RYPE]
Project = "Input"
Version = "1"
Kind = "library"
[dependencies]
Device = "rype:gamepad"
XR = "rype:vr"
'@)
[IO.File]::WriteAllText("$lib\src\values.ryp", @'
using RYPE.gamepad.controller::true;
using RYPE.vr.openxr::true;
publ func Inputs( -> int { return PadSouth + XrRight; })
'@)
[IO.File]::WriteAllText("$app\RYPE.toml", $manifest.Replace('[dependencies]', $devices) + [Environment]::NewLine + 'Shared = "../input"')
[IO.File]::WriteAllText("$app\src\main.ryp", @'
using Input.values::true;
using RYPE.gamepad.controller::true;
using RYPE.vr.openxr::true;
publ func main( { return Func("Inputs") + XrLeft + PadEast; })
'@)
$output = & $Compiler run $app --exclude Unused
if ($LASTEXITCODE -or $output -ne '4') { throw "Device dependency resolution failed. $output" }
'Device package checks passed for local names, opt-in, disabling, errors and shared dependencies.'
