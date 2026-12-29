param(
    [string]$Compiler = "$PSScriptRoot\..\target\release\rype.exe",
    [string]$SDL3 = $env:RYPE_SDL3_SDK
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..").Path
$Compiler = (Resolve-Path $Compiler).Path
$project = "$root\target\gamepad-tests"
[void](New-Item -ItemType Directory -Force -Path "$project\src", "$project\empty")

# An unavailable backend should leave the executable usable.
$exe = & $Compiler compile "$root\Examples\Gamepad" --name Gamepad --exclude Unused
if ($LASTEXITCODE) { throw 'Gamepad example failed to build' }
Copy-Item -LiteralPath $exe -Destination "$project\empty\Gamepad.exe"
$output = & "$project\empty\Gamepad.exe"
if ($LASTEXITCODE) { throw 'Example failed without a local SDL3.dll' }
if (!(Test-Path "$env:SystemRoot\System32\SDL3.dll") -and $output -cne 'SDL3 unavailable') {
    throw "Expected missing SDL3 diagnostic. Got $output"
}
"Gamepad example without a local SDL3.dll returned '$output'."

if (!$SDL3) {
    'Pass -SDL3 with the SDL3 Visual C++ development package to exercise virtual gamepads.'
    return
}

$SDL3 = (Resolve-Path $SDL3).Path
$bin = "$project\target\release"
[void](New-Item -ItemType Directory -Force -Path $bin)
Copy-Item -LiteralPath "$SDL3\lib\x64\SDL3.dll" -Destination $bin
Copy-Item -LiteralPath "$root\Examples\Gamepad\RYPE.toml" -Destination $project
[IO.File]::WriteAllText("$project\virtual.c", @'
#include <SDL3/SDL.h>

// Exercise SDL's own mappings using virtual gamepads with known USB IDs.
__declspec(dllexport) uint32_t AttachPad(uint32_t kind) {
    static const Uint16 vendor[] = {0x045e, 0x057e, 0x054c};
    static const Uint16 product[] = {0x02d1, 0x2009, 0x0ce6};
    if (kind >= 3) return 0;
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.vendor_id = vendor[kind];
    desc.product_id = product[kind];
    desc.naxes = 6;
    desc.nbuttons = 21;
    desc.name = "RYPE virtual gamepad";
    return SDL_AttachVirtualJoystick(&desc);
}

// Hardware can already be present. Only touch the new virtual devices.
__declspec(dllexport) int32_t FindPad(uint32_t id) {
    int n = 0, found = -1;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    for (int i = 0; ids && i < n; i++) if (ids[i] == id) found = i;
    SDL_free(ids);
    return found;
}

__declspec(dllexport) uint8_t PressPad(uint32_t id, uint8_t down) {
    SDL_Gamepad *pad = SDL_GetGamepadFromID(id);
    if (!pad || !SDL_IsJoystickVirtual(id)) return 0;
    SDL_Joystick *joy = SDL_GetGamepadJoystick(pad);
    return SDL_SetJoystickVirtualButton(joy, SDL_GAMEPAD_BUTTON_SOUTH, down) &&
        SDL_SetJoystickVirtualButton(joy, SDL_GAMEPAD_BUTTON_DPAD_UP, down) &&
        SDL_SetJoystickVirtualAxis(joy, SDL_GAMEPAD_AXIS_LEFTX, down ? -32768 : 0) &&
        SDL_SetJoystickVirtualAxis(joy, SDL_GAMEPAD_AXIS_RIGHTY, down ? 32767 : 0) &&
        SDL_SetJoystickVirtualAxis(joy, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, down ? 32767 : -32768);
}

__declspec(dllexport) uint8_t DetachPad(uint32_t id) {
    return SDL_DetachVirtualJoystick(id);
}

__declspec(dllexport) uint8_t IsOpen(uint32_t id) {
    return SDL_GetGamepadFromID(id) != NULL;
}
'@)
[IO.File]::WriteAllText("$project\src\main.ryp", @'
using RYPE.gamepad.controller::true;
extern func AttachPad(var u32 kind -> u32) from "Virtual.dll";
extern func FindPad(var u32 id -> i32) from "Virtual.dll";
extern func PressPad(var u32 id, var bool down -> bool) from "Virtual.dll";
extern func DetachPad(var u32 id -> bool) from "Virtual.dll";
extern func IsOpen(var u32 id -> bool) from "Virtual.dll";

func CheckPad(var u32 kind, var string family, label -> string {
    var u32 id = Func("AttachPad", kind);
    if not id { return "attach"; }
    var i32 index = Func("FindPad", id);
    if index < 0 or Func("Gamepad.Open", index) != id { return "open"; }
    if not Func("Gamepad.Connected", id) { return "connection"; }
    if Func("Gamepad.Family", id) != family or Func("Gamepad.Label", id, PadSouth) != label { return "mapping"; }
    if Func("Gamepad.Refresh", id, index) != id { return "refresh"; }
    if not (Func("Gamepad.Button", id, -1) is NILE) or not (Func("Gamepad.Axis", id, 6) is NILE) { return "bounds"; }
    if not Func("PressPad", id, true) { return "press"; }
    Func("Gamepad.Update");
    if not Func("Gamepad.Button", id, PadSouth) or not Func("Gamepad.Button", id, PadUp) { return "buttons"; }
    if Func("Gamepad.Button", id, PadEast) != false { return "east"; }
    if Func("Gamepad.AxisRaw", id, PadLeftX) != -32768 or Func("Gamepad.Axis", id, PadLeftX) != -1.0 { return "negative"; }
    if Func("Gamepad.Axis", id, PadRightY) != 1.0 or Func("Gamepad.Axis", id, PadRightTrigger) != 1.0 { return "positive"; }
    if not Func("PressPad", id, false) { return "release"; }
    Func("Gamepad.Update");
    if Func("Gamepad.Button", id, PadSouth) != false or Func("Gamepad.Axis", id, PadRightTrigger) != 0.0 { return "reset"; }
    if not Func("DetachPad", id) or Func("Gamepad.Connected", id) { return "detach"; }
    if not (Func("Gamepad.Button", id, PadSouth) is NILE) or not (Func("Gamepad.Axis", id, PadRightX) is NILE) { return "stale"; }

    var u32 next = Func("AttachPad", kind);
    if not next or Func("Gamepad.Refresh", id, Func("FindPad", next)) != next { return "reconnect"; }
    if Func("IsOpen", id) or not Func("Gamepad.Connected", next) { return "stale handle"; }
    Func("Gamepad.Close", next);
    if Func("IsOpen", next) or not Func("DetachPad", next) { return "close"; }
    return "ok";
})

publ func main( {
    if not Func("Gamepad.Init") { return "init"; }
    if not (Func("Gamepad.Open", 4294967295) is NILE) or Func("Gamepad.Connected", NILE) { return "invalid"; }
    var string xbox = Func("CheckPad", 0, "Xbox", "A");
    var string nintendo = Func("CheckPad", 1, "Nintendo", "B");
    var string playstation = Func("CheckPad", 2, "PlayStation", "Cross");
    Func("Gamepad.Quit");
    return Func("cat", xbox, " ", nintendo, " ", playstation);
})
'@)

$saved = @($env:PATH, $env:INCLUDE, $env:LIB)
try {
    foreach ($line in Get-Content -Encoding UTF8 -LiteralPath "$root\target\msvc.env") {
        if ($line -match '^(PATH|INCLUDE|LIB)=(.*)$') {
            [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2])
        }
    }
    & cl.exe /nologo /std:c17 /O2 /LD "/I$SDL3\include" "$project\virtual.c" "$SDL3\lib\x64\SDL3.lib" "/Fo$bin\Virtual.obj" "/Fe$bin\Virtual.dll"
    if ($LASTEXITCODE) { throw 'Virtual gamepad fixture build failed' }
} finally {
    $env:PATH, $env:INCLUDE, $env:LIB = $saved
}

$result = & $Compiler run $project --name VirtualPads --exclude Unused
if ($LASTEXITCODE -or $result -cne 'ok ok ok') {
    throw "Virtual gamepad checks failed (Xbox, Nintendo, PlayStation) $result"
}
'SDL3 virtual Xbox, Nintendo and PlayStation input, mappings, disconnect and reconnection passed.'
