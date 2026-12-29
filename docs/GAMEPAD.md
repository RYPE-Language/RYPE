# Gamepad input

RYPE uses [SDL3 gamepad mappings](https://wiki.libsdl.org/SDL3/CategoryGamepad) for Xbox, PlayStation, Nintendo Switch Pro, Joy-Con and other recognized controllers. Pair the controller with the operating system or connect it over USB. The OS, device firmware and SDL mapping determine which controls are available.

## Try it on Windows

The Windows installer includes SDL3. For matching Windows targets, `rype compile` and `rype run` copy `SDL3.dll` and its license beside gamepad output. Existing runtime files are preserved. When you distribute your own gamepad app, include those files with it. If you used the installer, you can skip the download and copy below.

Get a matching SDL3 runtime from the [official releases](https://github.com/libsdl-org/SDL/releases). The following example assumes the x64 Visual C++ development archive was unpacked into `C:\SDK\SDL3`. Run from the RYPE checkout.

```powershell
$gamepad = .\target\release\rype.exe compile Examples\Gamepad --name Gamepad --exclude Unused
Copy-Item C:\SDK\SDL3\lib\x64\SDL3.dll (Split-Path $gamepad)
& $gamepad 100
```

The [example](../Examples/Gamepad/src/main.ryp) takes one sample by default. Passing `100` prints 100 samples about 100 ms apart, so you can try reconnecting a controller. It displays the family, south button label and state, left stick X and right trigger.

SDL is loaded on demand. Use `SDL3.dll` next to the executable on Windows. On Linux and macOS make `libSDL3.so.0` or `libSDL3.dylib` available on the system loader's search path. SDL is a separate runtime dependency. Use SDL 3.2 or newer.

## Add to a project

Add the entry to the project's `RYPE.toml` under `[dependencies]`.

```toml
[dependencies]
Gamepad = "rype:gamepad"
```

Import the [controller module](../src/gamepad/controller.ryp) in each file that uses it. For one sample, this code returns a normalized horizontal direction or `NILE` when unavailable.

```ryp
using RYPE.gamepad.controller::true;

publ func main( {
    if not Func("Gamepad.Init") { return NILE; }
    var u32 pad = Func("Gamepad.Open", 0);
    Func("Gamepad.Update");
    var f64 move = Func("Gamepad.Axis", pad, PadLeftX);
    Func("Gamepad.Close", pad);
    Func("Gamepad.Quit");
    return move;
})
```

## Polling and hotplug

- Call `Gamepad.Init` on the main thread. It returns `true` on success, `false` if initialization fails and `NILE` if SDL3 or the initialization function is missing. Pair each success with one `Gamepad.Quit`.
- `Gamepad.Open(index)` accepts a zero-based position in the connected list. Keep its returned `u32` instance ID across frames. A missing device gives `NILE`. Close each successful open once with `Gamepad.Close(id)`, even after disconnection.
- Call `Gamepad.Update` once per frame if the host doesn't already [pump SDL gamepad input](https://wiki.libsdl.org/SDL3/SDL_UpdateGamepads). The package leaves the host's event queue untouched. The console example disables joystick and gamepad events since it polls state directly.
- `Gamepad.Connected(id)` checks an open device. For one player, assign `pad = Func("Gamepad.Refresh", pad, 0);` to keep a connected device or close the disconnected one and try opening the first available device. When none is present, retry periodically. Opening [enumerates devices](https://wiki.libsdl.org/SDL3/SDL_GetGamepads) and releases the temporary list immediately.
- For multiple players, keep each ID separately. Device positions can change after hotplug. Check for duplicate IDs before assigning a replacement to a player.

## Read controls

`Gamepad.Family(id)` returns `"Xbox"`, `"Nintendo"`, `"PlayStation"` or `"Other"`. `Gamepad.Label(id, button)` returns the [mapped face label](https://wiki.libsdl.org/SDL3/SDL_GetGamepadButtonLabel) or `NILE` for an unknown label. `Gamepad.Button(id, button)` returns a boolean. Button, axis and family queries return `NILE` for an invalid or disconnected ID.

| Position | Xbox | Nintendo Switch Pro | PlayStation |
| --- | --- | --- | --- |
| `PadSouth` | A | B | Cross |
| `PadEast` | B | A | Circle |
| `PadWest` | X | Y | Square |
| `PadNorth` | Y | X | Triangle |

Other buttons include `PadUp`, `PadDown`, `PadLeft`, `PadRight`, `PadStart`, `PadBack`, `PadGuide`, `PadLeftShoulder`, `PadRightShoulder`, `PadLeftStick`, `PadRightStick`, `PadTouchpad`, `PadMisc` and the left and right paddles. Unmapped buttons on an open device read as released.

| Axis | `Gamepad.AxisRaw(id, axis)` | `Gamepad.Axis(id, axis)` |
| --- | --- | --- |
| `PadLeftX`, `PadLeftY`, `PadRightX`, `PadRightY` | −32,768 to 32,767 | −1 to 1 |
| `PadLeftTrigger`, `PadRightTrigger` | 0 to 32,767 | 0 to 1 |

[Ranges follow SDL](https://wiki.libsdl.org/SDL3/SDL_GamepadAxis). Left and up are negative. Set the stick dead zone in the application to suit the device.

## Verify

Run `./tests/gamepad.ps1` to check startup without a local runtime. Pass `-SDL3 C:\SDK\SDL3` to exercise a real SDL3 library with three virtual gamepads. The test checks mappings, button press and release, signed stick limits, a trigger, stale IDs and reconnection. Virtual tests do not exercise Bluetooth, USB drivers or physical hardware.
