// Create a zeroed RypeXrActions with rype_xr_create once for the session.
// Call read_grips once after xrWaitFrame. Keep rendering in the host.
// Destroy the actions with rype_xr_destroy before destroying the session.
#include "host.h"
#ifdef __ANDROID__
#include "libRypeVR.native.h"
#else
#include "RypeVR.native.h"
#endif

XrResult read_grips(const RypeXrActions *actions, XrSpace base,
                    const XrFrameState *frame, int32_t *mask) {
    if (!mask) return XR_ERROR_VALIDATION_FAILURE;
    *mask = 0;
    if (!frame) return XR_ERROR_VALIDATION_FAILURE;
    RypeXrFrame snapshot;
    XrResult result = rype_xr_poll(actions, base, frame->predictedDisplayTime, &snapshot);
    if (result != XR_SUCCESS) return result;
    if (rype_native_GrabMask(snapshot.bytes, sizeof snapshot.bytes, mask) != RYPE_NATIVE_OK)
        return XR_ERROR_RUNTIME_FAILURE;
    return XR_SUCCESS;
}
