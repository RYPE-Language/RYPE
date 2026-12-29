// Exercise the real frame encoder and compiled RYPE module with scripted
// OpenXR calls. The fixture links without a loader or a running headset.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "rype_openxr.h"
#include "RypeVR.native.h"

#define ID(type, n) ((type)(uintptr_t)(n))
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "VR check failed at line %d: %s\n", __LINE__, #expr); exit(1); \
} } while (0)

static RypeXrInput input = {
    ID(XrSpace, 1), { ID(XrSpace, 2), ID(XrSpace, 3) }, { 11, 12 },
    ID(XrAction, 4), ID(XrAction, 5), ID(XrAction, 6)
};
static XrTime timeNs = INT64_C(0x7123456789abcdef);
static XrSpaceLocationFlags flags[3];
static float height = -1.625f;
static float trigger[2] = {0, 0.75f};
static XrBool32 active = XR_TRUE;
static XrResult lastResult = XR_SUCCESS;
static int queries;

XRAPI_ATTR XrResult XRAPI_CALL xrLocateSpace(XrSpace space, XrSpace base, XrTime time,
                                              XrSpaceLocation *location) {
    CHECK(base == ID(XrSpace, 8) && time == timeNs);
    CHECK(location->type == XR_TYPE_SPACE_LOCATION && !location->next);
    int device = space == input.view ? 0 : space == input.grip[0] ? 1 : 2;
    CHECK(device != 2 || space == input.grip[1]);
    location->locationFlags = flags[device];
    location->pose.position.y = height;
    location->pose.orientation.w = device == 1 ? -1.0f : 1.0f;
    return XR_SUCCESS;
}

static int hand_index(XrSession session, const XrActionStateGetInfo *info, XrAction expected) {
    CHECK(session == ID(XrSession, 7));
    CHECK(info->type == XR_TYPE_ACTION_STATE_GET_INFO && !info->next && info->action == expected);
    ++queries;
    if (info->subactionPath == input.hand[0]) return 0;
    CHECK(info->subactionPath == input.hand[1]);
    return 1;
}

XRAPI_ATTR XrResult XRAPI_CALL xrGetActionStatePose(XrSession session,
        const XrActionStateGetInfo *info, XrActionStatePose *pose) {
    hand_index(session, info, input.gripPose);
    CHECK(pose->type == XR_TYPE_ACTION_STATE_POSE && !pose->next);
    pose->isActive = active;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrGetActionStateBoolean(XrSession session,
        const XrActionStateGetInfo *info, XrActionStateBoolean *button) {
    int hand = hand_index(session, info, input.select);
    CHECK(button->type == XR_TYPE_ACTION_STATE_BOOLEAN && !button->next);
    button->isActive = active;
    button->currentState = hand == 0 ? XR_TRUE : XR_FALSE;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrGetActionStateFloat(XrSession session,
        const XrActionStateGetInfo *info, XrActionStateFloat *axis) {
    int hand = hand_index(session, info, input.trigger);
    CHECK(axis->type == XR_TYPE_ACTION_STATE_FLOAT && !axis->next);
    axis->isActive = active;
    axis->currentState = trigger[hand];
    return hand == 1 ? lastResult : XR_SUCCESS;
}

void test_actions(XrTime time);

int main(void) {
    RypeXrFrame frame;
    int32_t grab;
    int64_t stamp;
    uint8_t tracked;
    double value;
    #define FRAME frame.bytes, sizeof frame.bytes
    #define SAMPLE(focus) rype_xr_sample(ID(XrSession, 7), &input, ID(XrSpace, 8), timeNs, focus, &frame)
    XrSpaceLocationFlags full = XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT |
        XR_SPACE_LOCATION_POSITION_TRACKED_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
    flags[0] = flags[1] = flags[2] = full;
    test_actions(timeNs);

    CHECK(SAMPLE(XR_TRUE) == XR_SUCCESS);
    CHECK(rype_native_FrameTime(FRAME, &stamp) == RYPE_NATIVE_OK && stamp == timeNs);
    CHECK(rype_native_HeadHeight(FRAME, &value) == RYPE_NATIVE_OK && value == height);
    CHECK(rype_native_Orientation(FRAME, 1, 3, &value) == RYPE_NATIVE_OK && value == -1);
    CHECK(rype_native_Orientation(FRAME, 2, 4, &value) == RYPE_NATIVE_NIL);
    CHECK(rype_native_IsTracked(FRAME, -1, &tracked) == RYPE_NATIVE_NIL);
    CHECK(rype_native_IsTracked(FRAME, 3, &tracked) == RYPE_NATIVE_NIL);
    CHECK(rype_native_HandTrigger(FRAME, 0, &value) == RYPE_NATIVE_NIL);
    CHECK(rype_native_HandTrigger(FRAME, 1, &value) == RYPE_NATIVE_OK && value == 0);
    CHECK(rype_native_HandTrigger(FRAME, 2, &value) == RYPE_NATIVE_OK && value == 0.75);
    CHECK(rype_native_GrabMask(FRAME, &grab) == RYPE_NATIVE_OK && grab == 3);
    for (size_t n = 0; n < sizeof frame.bytes; ++n) {
        CHECK(rype_native_FrameTime(frame.bytes, n, &stamp) == RYPE_NATIVE_NIL);
        CHECK(rype_native_GrabMask(frame.bytes, n, &grab) == RYPE_NATIVE_NIL);
    }
    ++frame.bytes[3]; // incompatible frame version
    CHECK(rype_native_FrameTime(FRAME, &stamp) == RYPE_NATIVE_NIL);

    // A valid estimate can be displayed, but does not count as active tracking.
    flags[1] &= ~XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
    CHECK(SAMPLE(XR_TRUE) == XR_SUCCESS);
    CHECK(rype_native_IsTracked(FRAME, 1, &tracked) == RYPE_NATIVE_OK && !tracked);
    CHECK(rype_native_Orientation(FRAME, 1, 3, &value) == RYPE_NATIVE_OK && value == -1);
    CHECK(rype_native_GrabMask(FRAME, &grab) == RYPE_NATIVE_OK && grab == 2);
    flags[1] = full;
    flags[2] &= ~XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
    CHECK(SAMPLE(XR_TRUE) == XR_SUCCESS);
    CHECK(rype_native_Orientation(FRAME, 2, 3, &value) == RYPE_NATIVE_NIL);
    CHECK(rype_native_GrabMask(FRAME, &grab) == RYPE_NATIVE_OK && grab == 1);

    flags[2] = full;
    height = NAN;
    trigger[1] = 1.5f;
    CHECK(SAMPLE(XR_TRUE) == XR_SUCCESS);
    CHECK(rype_native_HeadHeight(FRAME, &value) == RYPE_NATIVE_NIL);
    CHECK(rype_native_HandTrigger(FRAME, 2, &value) == RYPE_NATIVE_NIL);
    height = 1.5f;
    trigger[1] = 1.0f;
    active = XR_FALSE;
    CHECK(SAMPLE(XR_TRUE) == XR_SUCCESS);
    CHECK(rype_native_HandTrigger(FRAME, 2, &value) == RYPE_NATIVE_NIL);
    CHECK(rype_native_GrabMask(FRAME, &grab) == RYPE_NATIVE_OK && grab == 0);

    active = XR_TRUE;
    queries = 0;
    CHECK(SAMPLE(XR_FALSE) == XR_SUCCESS && queries == 0);
    CHECK(rype_native_HeadHeight(FRAME, &value) == RYPE_NATIVE_OK && value == height);
    CHECK(rype_native_GrabMask(FRAME, &grab) == RYPE_NATIVE_OK && grab == 0);

    // Even a qualified success late in sampling must not expose a partial frame.
    lastResult = XR_SESSION_LOSS_PENDING;
    CHECK(SAMPLE(XR_TRUE) == lastResult);
    CHECK(rype_native_GrabMask(FRAME, &grab) == RYPE_NATIVE_NIL);
    lastResult = XR_ERROR_SESSION_LOST;
    CHECK(SAMPLE(XR_TRUE) == lastResult);
    CHECK(rype_native_HeadHeight(FRAME, &value) == RYPE_NATIVE_NIL);
    lastResult = XR_SUCCESS;
    timeNs = INT64_MAX;
    CHECK(SAMPLE(XR_TRUE) == XR_SUCCESS);
    CHECK(rype_native_FrameTime(FRAME, &stamp) == RYPE_NATIVE_OK && stamp == timeNs);
    timeNs = 0;
    CHECK(SAMPLE(XR_TRUE) == XR_ERROR_TIME_INVALID);
    CHECK(rype_native_FrameTime(FRAME, &stamp) == RYPE_NATIVE_NIL);
    puts("OpenXR input checks passed with a simulated runtime.");
    return 0;
}
