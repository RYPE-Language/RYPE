# OpenXR input for PCVR and standalone VR

The [VR example](../Examples/VR/src/main.ryp) reads head and controller poses, select buttons and triggers inside a native OpenXR app. The app owns the OpenXR instance, session, reference space, frame loop, GPU rendering and packaging. RYPE supplies a native library and a [C/C++ input bridge](../src/vr/rype_openxr.h). For stereo rendering the host still obtains per-eye views and projection data with [`xrLocateViews`](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrLocateViews.html).

## Build the library

From the RYPE root, use the [Windows compiler](../CLI.md#build-the-compiler) to build for the host you need.

```powershell
rype compile Examples/VR --lib --name RypeVR
rype compile Examples/VR --lib --name RypeVR --target linux-x86_64
rype compile Examples/VR --lib --name libRypeVR --target android-arm64
```

| Host | Output under `Examples/VR/target/` | Integration |
| --- | --- | --- |
| Windows x64 PCVR | `release/RypeVR.dll` | Link `RypeVR.lib` and put the DLL beside the executable. |
| Linux x86-64 PCVR | `linux-x86_64/release/RypeVR.so` | Link the shared object and include it in the runtime library search path. |
| Android ARM64 standalone | `android-arm64/release/libRypeVR.so` | Set `ANDROID_NDK_HOME` to the absolute Windows path of the [Android NDK](https://developer.android.com/ndk/guides/other_build_systems) before compiling. Link and package the library with the host app for `arm64-v8a`. RYPE targets API 26. |

Compile [host.c](../Examples/VR/src/host.c) in your app with `src/vr`, the output directory containing the matching `.native.h` file and the [OpenXR SDK](https://github.com/KhronosGroup/OpenXR-SDK) include directory on the compiler's include path. Link your app with the OpenXR loader and the RYPE library. Use the headset platform's runtime, app manifest and graphics setup.

## Add the module to your project

Add the dependency to [RYPE.toml](../Examples/VR/RYPE.toml).

```toml
[dependencies]
VR = "rype:vr"
```

Import the [module](../src/vr/openxr.ryp) in each caller. A native export receives a borrowed buffer for the duration of the call.

```ryp
using RYPE.vr.openxr::true;

publ native func RightPress(var buffer frame -> bool {
    return Func("XrSelect", frame, XrRight);
})
```

## Connect a running session

### Use the default actions

Use [actions.h](../src/vr/actions.h) if the app has no existing action sets. OpenXR allows one [attachment of action sets](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrAttachSessionActionSets.html) per session.

1. Zero a persistent `RypeXrActions actions`. After creating a session, call `rype_xr_create(instance, session, &actions)` once. Continue only on `XR_SUCCESS`.
2. For each running frame, pass the chosen base space and the [predicted display time](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrWaitFrame.html) to `rype_xr_poll`. It [syncs actions](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrSyncActions.html) and samples poses for that time. When the session lacks focus, the head can still be located and hand input becomes inactive.
3. Read outputs only on success. The example's `GrabMask` uses bit 0 for left and bit 1 for right. Each hand needs focus, a fully tracked grip, and either a pressed select button or a trigger value of at least 0.75.
4. Call `rype_xr_destroy(&actions)` before destroying the session. Recreate actions with the next session.

The [example host helper](../Examples/VR/src/host.h) combines polling and the RYPE call. Use it once after a successful `xrWaitFrame`.

```c
int32_t held = 0;
XrResult status = read_grips(&actions, base, &frameState, &held);
if (status == XR_SUCCESS) {
    int left = (held & 1) != 0;
    int right = (held & 2) != 0;
    // Apply left and right to gameplay for this frame.
}
// Route other statuses to the host's OpenXR error and session handlers.
```

The default setup [suggests bindings](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrSuggestInteractionProfileBindings.html) for the Khronos simple controller, Oculus Touch, Valve Index and HTC Vive controller profiles. The simple controller uses select only. Touch maps left X and right A, Index uses A, and Vive uses the trigger click. All four suggest grip poses. Physical support and final bindings depend on the runtime.

### Reuse the host's actions

For an app that already manages input, fill a zeroed `RypeXrInput` with the host's handles. Set `view` to a VIEW reference space. Use index 0 for left and 1 for right in `hand` and `grip`. Set the hand paths to `/user/hand/left` and `/user/hand/right`. Use one [action space](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrCreateActionSpace.html) per hand for the `gripPose` pose action. Supply a boolean `select` action and a float `trigger` action with the same hand subaction paths. Leave optional actions null or a missing hand's path at `XR_NULL_PATH`.

After the host's own `xrSyncActions`, call `rype_xr_sample(session, &input, base, predictedDisplayTime, focused, &frame)`. Pass `XR_TRUE` on `XR_SUCCESS` and `XR_FALSE` on `XR_SESSION_NOT_FOCUSED`. Handle other sync results in the host without using old input. Any sampling result other than `XR_SUCCESS` clears the output frame, including `XR_SESSION_LOSS_PENDING`.

## Read a frame

Use `XrHead`, `XrLeft` and `XrRight` for device IDs 0, 1 and 2. Use `XrX`, `XrY`, `XrZ` and `XrW` for axes. The bridge writes 112 bytes into caller-owned storage. The bridge and RYPE getters need no per-frame heap allocation. The OpenXR runtime manages its own memory.

| RYPE function | Meaning |
| --- | --- |
| `XrValid(frame)` | Checks size, signature, version, focus byte and a positive timestamp. |
| `XrTimeNs(frame)`, `XrFocused(frame)` | Predicted display time in [OpenXR nanoseconds](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrTime.html) and session focus. |
| `XrPosition(frame, device, axis)` | X, Y or Z in meters relative to the selected base. Y is height above the floor only with a floor-relative origin. |
| `XrOrientation(frame, device, axis)` | Quaternion component X, Y, Z or W. |
| `XrPositionTracked(frame, device)`, `XrOrientationTracked(frame, device)`, `XrTracked(frame, device)` | Active positional tracking, rotational tracking, or both. Valid estimates remain readable when tracking drops. [OpenXR location flags](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrSpaceLocationFlagBits.html) |
| `XrSelect(frame, hand)`, `XrSelectChanged(frame, hand)` | Current select state and whether it changed since the previous action sync. |
| `XrTrigger(frame, hand)` | Analog trigger in [0, 1]. A released active trigger returns zero. |

An absent measurement or invalid index returns `NILE`. The [native ABI](../integrations/native/README.md#call-contract) reports `RYPE_NATIVE_NIL` and leaves the output unchanged. Version 1 stores pose components in signed millionths, limiting coordinates to about ±2,147 meters. Trigger values use increments of 1/32,768. Nonfinite or out-of-range input is unavailable.

## Test without a headset

```powershell
.\tests\vr.ps1 -OpenXRInclude C:\OpenXR-SDK\include
```

The [Windows test](../tests/vr.c) links scripted OpenXR calls with the compiled example. It checks partial tracking, hand selection, trigger limits, focus loss, truncated frames and session loss. The [action tests](../tests/vr-actions.c) also exercise the host helper, including cleanup when attaching actions fails.

With the NDK configured, add `-WithAndroid` to compile the Android host object and check the ARM64 library's exports and segment alignment. Device testing is still needed to confirm bindings and tracking on a specific headset.
