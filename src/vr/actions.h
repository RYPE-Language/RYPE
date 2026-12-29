// Optional action setup for a host without existing OpenXR action sets.
// Hosts with existing bindings can populate RypeXrInput directly instead.
#ifndef RYPE_XR_ACTIONS_H
#define RYPE_XR_ACTIONS_H

#include "rype_openxr.h"
#include <stdio.h>

typedef struct RypeXrActions {
    RypeXrInput input;
    XrActionSet set;
    XrSession session;
} RypeXrActions;

static inline void rype_xr_destroy(RypeXrActions *actions) {
    if (!actions) return;
    for (int i = 0; i < 2; ++i)
        if (actions->input.grip[i]) xrDestroySpace(actions->input.grip[i]);
    if (actions->input.view) xrDestroySpace(actions->input.view);
    if (actions->set) xrDestroyActionSet(actions->set);
    memset(actions, 0, sizeof *actions);
}

static inline XrResult rype_xr_action(RypeXrActions *actions, XrActionType type,
                                      const char *name, XrAction *out) {
    XrActionCreateInfo info;
    memset(&info, 0, sizeof info);
    info.type = XR_TYPE_ACTION_CREATE_INFO;
    info.actionType = type;
    info.countSubactionPaths = 2;
    info.subactionPaths = actions->input.hand;
    snprintf(info.actionName, sizeof info.actionName, "%s", name);
    snprintf(info.localizedActionName, sizeof info.localizedActionName, "%s", name);
    return xrCreateAction(actions->set, &info, out);
}

static inline XrResult rype_xr_bind(XrInstance instance, const RypeXrInput *input,
                                    const char *profile, const char *left, const char *right,
                                    int analog) {
    XrActionSuggestedBinding bindings[6];
    XrInteractionProfileSuggestedBinding info;
    memset(&info, 0, sizeof info);
    info.type = XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING;
    info.suggestedBindings = bindings;
    XrResult result = xrStringToPath(instance, profile, &info.interactionProfile);
    if (result != XR_SUCCESS) return result;
    for (unsigned i = 0; i < 2; ++i) {
        const char *paths[] = {"grip/pose", i ? right : left, "trigger/value"};
        XrAction actions[] = {input->gripPose, input->select, input->trigger};
        for (int j = 0; j < (analog ? 3 : 2); ++j) {
            char path[XR_MAX_PATH_LENGTH];
            snprintf(path, sizeof path, "/user/hand/%s/input/%s", i ? "right" : "left", paths[j]);
            XrActionSuggestedBinding *binding = &bindings[info.countSuggestedBindings++];
            binding->action = actions[j];
            result = xrStringToPath(instance, path, &binding->binding);
            if (result != XR_SUCCESS) return result;
        }
    }
    return xrSuggestInteractionProfileBindings(instance, &info);
}

// Once per new session, before the first frame. The caller supplies a fresh,
// zero-initialized actions object and keeps the instance and session alive.
static inline XrResult rype_xr_create(XrInstance instance, XrSession session, RypeXrActions *actions) {
    if (!actions || !instance || !session || actions->set) return XR_ERROR_VALIDATION_FAILURE;
    XrResult result;
    XrActionSetCreateInfo set;
    XrReferenceSpaceCreateInfo view;
    XrActionSpaceCreateInfo grip;
    XrSessionActionSetsAttachInfo attach;
    RypeXrInput *input = &actions->input;
    memset(actions, 0, sizeof *actions);
    memset(&set, 0, sizeof set);
    memset(&view, 0, sizeof view);
    memset(&grip, 0, sizeof grip);
    memset(&attach, 0, sizeof attach);
    set.type = XR_TYPE_ACTION_SET_CREATE_INFO;
    memcpy(set.actionSetName, "rype_input", sizeof "rype_input");
    memcpy(set.localizedActionSetName, "RYPE Input", sizeof "RYPE Input");
#define RYPE_XR_TRY(call) do { result = (call); if (result != XR_SUCCESS) goto fail; } while (0)
    RYPE_XR_TRY(xrCreateActionSet(instance, &set, &actions->set));
    RYPE_XR_TRY(xrStringToPath(instance, "/user/hand/left", &input->hand[0]));
    RYPE_XR_TRY(xrStringToPath(instance, "/user/hand/right", &input->hand[1]));
    RYPE_XR_TRY(rype_xr_action(actions, XR_ACTION_TYPE_POSE_INPUT, "grip", &input->gripPose));
    RYPE_XR_TRY(rype_xr_action(actions, XR_ACTION_TYPE_BOOLEAN_INPUT, "select", &input->select));
    RYPE_XR_TRY(rype_xr_action(actions, XR_ACTION_TYPE_FLOAT_INPUT, "trigger", &input->trigger));

    static const struct { const char *path, *left, *right; int analog; } profiles[] = {
        {"/interaction_profiles/khr/simple_controller", "select/click", "select/click", 0},
        {"/interaction_profiles/oculus/touch_controller", "x/click", "a/click", 1},
        {"/interaction_profiles/valve/index_controller", "a/click", "a/click", 1},
        {"/interaction_profiles/htc/vive_controller", "trigger/click", "trigger/click", 1}
    };
    for (unsigned i = 0; i < sizeof profiles / sizeof *profiles; ++i) {
        result = rype_xr_bind(instance, input, profiles[i].path, profiles[i].left,
                              profiles[i].right, profiles[i].analog);
        if (result != XR_SUCCESS && result != XR_ERROR_PATH_UNSUPPORTED) goto fail;
    }
    view.type = XR_TYPE_REFERENCE_SPACE_CREATE_INFO;
    view.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    view.poseInReferenceSpace.orientation.w = 1.0f;
    RYPE_XR_TRY(xrCreateReferenceSpace(session, &view, &input->view));
    grip.type = XR_TYPE_ACTION_SPACE_CREATE_INFO;
    grip.action = input->gripPose;
    grip.poseInActionSpace.orientation.w = 1.0f;
    for (unsigned i = 0; i < 2; ++i) {
        grip.subactionPath = input->hand[i];
        RYPE_XR_TRY(xrCreateActionSpace(session, &grip, &input->grip[i]));
    }
    attach.type = XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO;
    attach.countActionSets = 1;
    attach.actionSets = &actions->set;
    RYPE_XR_TRY(xrAttachSessionActionSets(session, &attach));
#undef RYPE_XR_TRY
    actions->session = session;
    return XR_SUCCESS;
fail:
    rype_xr_destroy(actions);
    return result;
}

static inline XrResult rype_xr_poll(const RypeXrActions *actions, XrSpace base,
                                    XrTime displayTime, RypeXrFrame *out) {
    if (!out) return XR_ERROR_VALIDATION_FAILURE;
    memset(out, 0, sizeof *out);
    if (!actions || !actions->session || !actions->set || !base) return XR_ERROR_VALIDATION_FAILURE;
    XrActiveActionSet active = {actions->set, XR_NULL_PATH};
    XrActionsSyncInfo info;
    memset(&info, 0, sizeof info);
    info.type = XR_TYPE_ACTIONS_SYNC_INFO;
    info.countActiveActionSets = 1;
    info.activeActionSets = &active;
    XrResult result = xrSyncActions(actions->session, &info);
    if (result != XR_SUCCESS && result != XR_SESSION_NOT_FOCUSED) return result;
    return rype_xr_sample(actions->session, &actions->input, base, displayTime,
                          result == XR_SUCCESS ? XR_TRUE : XR_FALSE, out);
}
#endif
