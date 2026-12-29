// RYPE OpenXR input bridge. The application owns all handles and frame timing.
#ifndef RYPE_OPENXR_H
#define RYPE_OPENXR_H

#include <openxr/openxr.h>
#include <stdint.h>
#include <string.h>

typedef struct RypeXrInput {
    XrSpace view;           // VIEW reference space
    XrSpace grip[2];        // left and right action spaces for gripPose
    XrPath hand[2];         // /user/hand/left and /user/hand/right
    XrAction gripPose;      // XR_ACTION_TYPE_POSE_INPUT
    XrAction select;        // XR_ACTION_TYPE_BOOLEAN_INPUT
    XrAction trigger;       // XR_ACTION_TYPE_FLOAT_INPUT
} RypeXrInput;

// Version 1, little endian. RXR + version, focus, 3 reserved bytes, time in ns,
// then three 32-byte records (head, left, right). No native pointers or padding.
typedef struct RypeXrFrame {
    uint8_t bytes[112];
} RypeXrFrame;

enum {
    RYPE_XR_POSITION = 1, RYPE_XR_ORIENTATION = 2,
    RYPE_XR_POSITION_TRACKED = 4, RYPE_XR_ORIENTATION_TRACKED = 8,
    RYPE_XR_SELECT_ACTIVE = 16, RYPE_XR_PRESSED = 32,
    RYPE_XR_TRIGGER_ACTIVE = 64, RYPE_XR_SELECT_CHANGED = 128
};

// A record carries flags, a reserved byte, a 16-bit trigger and seven signed
// millionths. Reject nonfinite and out-of-range coordinates before conversion.
static inline int rype_xr_encode(uint8_t *dst, float value) {
    double scaled = (double)value * 1000000.0;
    if (!(scaled >= INT32_MIN && scaled <= INT32_MAX)) return 0;
    uint32_t bits = (uint32_t)(int32_t)(scaled + (scaled < 0.0 ? -0.5 : 0.5));
    for (unsigned i = 0; i < 4; ++i) dst[i] = (uint8_t)(bits >> (8 * i));
    return 1;
}

static inline XrResult rype_xr_locate(XrSpace space, XrSpace base, XrTime time, uint8_t *dst) {
    XrSpaceLocation location;
    memset(&location, 0, sizeof location);
    location.type = XR_TYPE_SPACE_LOCATION;
    XrResult result = xrLocateSpace(space, base, time, &location);
    if (result != XR_SUCCESS) return result;

    // OpenXR allows a valid, inferred pose even when tracking is interrupted.
    XrSpaceLocationFlags flags = location.locationFlags;
    if (flags & XR_SPACE_LOCATION_POSITION_VALID_BIT) {
        XrVector3f v = location.pose.position;
        if (rype_xr_encode(dst + 4, v.x) && rype_xr_encode(dst + 8, v.y) &&
            rype_xr_encode(dst + 12, v.z)) {
            dst[0] |= RYPE_XR_POSITION;
            if (flags & XR_SPACE_LOCATION_POSITION_TRACKED_BIT) dst[0] |= RYPE_XR_POSITION_TRACKED;
        }
    }
    if (flags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT) {
        XrQuaternionf q = location.pose.orientation;
        if (rype_xr_encode(dst + 16, q.x) && rype_xr_encode(dst + 20, q.y) &&
            rype_xr_encode(dst + 24, q.z) && rype_xr_encode(dst + 28, q.w)) {
            dst[0] |= RYPE_XR_ORIENTATION;
            if (flags & XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT) dst[0] |= RYPE_XR_ORIENTATION_TRACKED;
        }
    }
    return XR_SUCCESS;
}

// Sample once per running frame, after xrWaitFrame and xrSyncActions. Pass
// XR_FALSE for focused when input is unavailable. Optional actions may be null.
// Any error or session-loss status invalidates the entire output immediately.
static inline XrResult rype_xr_sample(XrSession session, const RypeXrInput *input,
                                     XrSpace base, XrTime predictedDisplayTime,
                                     XrBool32 focused, RypeXrFrame *out) {
    if (!out) return XR_ERROR_VALIDATION_FAILURE;
    memset(out, 0, sizeof *out);
    if (!input || !session || !input->view || !base) return XR_ERROR_VALIDATION_FAILURE;
    if (predictedDisplayTime <= 0) return XR_ERROR_TIME_INVALID;

    RypeXrFrame frame = {{'R', 'X', 'R', 1}};
    frame.bytes[4] = focused ? 1 : 0;
    for (unsigned i = 0; i < 8; ++i)
        frame.bytes[8 + i] = (uint8_t)((uint64_t)predictedDisplayTime >> (8 * i));
    XrResult result = rype_xr_locate(input->view, base, predictedDisplayTime, frame.bytes + 16);
    if (result != XR_SUCCESS) return result;

    for (unsigned i = 0; focused && i < 2; ++i) {
        if (input->hand[i] == XR_NULL_PATH) continue;
        uint8_t *dst = frame.bytes + 48 + 32 * i;
        XrActionStateGetInfo get;
        memset(&get, 0, sizeof get);
        get.type = XR_TYPE_ACTION_STATE_GET_INFO;
        get.subactionPath = input->hand[i];
        if (input->gripPose && input->grip[i]) {
            XrActionStatePose pose;
            memset(&pose, 0, sizeof pose);
            pose.type = XR_TYPE_ACTION_STATE_POSE;
            get.action = input->gripPose;
            result = xrGetActionStatePose(session, &get, &pose);
            if (result != XR_SUCCESS) return result;
            if (pose.isActive) {
                result = rype_xr_locate(input->grip[i], base, predictedDisplayTime, dst);
                if (result != XR_SUCCESS) return result;
            }
        }
        if (input->select) {
            XrActionStateBoolean button;
            memset(&button, 0, sizeof button);
            button.type = XR_TYPE_ACTION_STATE_BOOLEAN;
            get.action = input->select;
            result = xrGetActionStateBoolean(session, &get, &button);
            if (result != XR_SUCCESS) return result;
            if (button.isActive) {
                dst[0] |= RYPE_XR_SELECT_ACTIVE;
                if (button.currentState) dst[0] |= RYPE_XR_PRESSED;
                if (button.changedSinceLastSync) dst[0] |= RYPE_XR_SELECT_CHANGED;
            }
        }
        if (input->trigger) {
            XrActionStateFloat trigger;
            memset(&trigger, 0, sizeof trigger);
            trigger.type = XR_TYPE_ACTION_STATE_FLOAT;
            get.action = input->trigger;
            result = xrGetActionStateFloat(session, &get, &trigger);
            if (result != XR_SUCCESS) return result;
            if (trigger.isActive && trigger.currentState >= 0 && trigger.currentState <= 1) {
                // Q1.15 keeps common thresholds like 0.5 and 0.75 exact.
                uint16_t level = (uint16_t)((double)trigger.currentState * 32768.0 + 0.5);
                dst[0] |= RYPE_XR_TRIGGER_ACTIVE;
                dst[2] = (uint8_t)level;
                dst[3] = (uint8_t)(level >> 8);
            }
        }
    }
    *out = frame;
    return XR_SUCCESS;
}

#endif
