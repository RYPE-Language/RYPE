// Exercise the example's default action set against the scripted input in vr.c.
#include <stdio.h>
#include <stdlib.h>
#include "host.h"

#define ID(T, n) ((T)(uintptr_t)(n))
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "VR action check failed at %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static unsigned profiles, spaces, sets;
static XrResult syncResult = XR_SUCCESS, attachResult = XR_SUCCESS;

XRAPI_ATTR XrResult XRAPI_CALL xrStringToPath(XrInstance instance, const char *path, XrPath *out) {
    CHECK(instance && path[0] == '/');
    *out = !strcmp(path, "/user/hand/left") ? 11 : !strcmp(path, "/user/hand/right") ? 12 : 13;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL xrCreateActionSet(XrInstance instance, const XrActionSetCreateInfo *info, XrActionSet *out) {
    CHECK(instance && info->type == XR_TYPE_ACTION_SET_CREATE_INFO && !sets);
    *out = ID(XrActionSet, 20);
    ++sets;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL xrCreateAction(XrActionSet set, const XrActionCreateInfo *info, XrAction *out) {
    CHECK(set && info->type == XR_TYPE_ACTION_CREATE_INFO && info->countSubactionPaths == 2);
    CHECK(info->subactionPaths[0] == 11 && info->subactionPaths[1] == 12);
    *out = ID(XrAction, info->actionType == XR_ACTION_TYPE_POSE_INPUT ? 4 :
                        info->actionType == XR_ACTION_TYPE_BOOLEAN_INPUT ? 5 : 6);
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL xrSuggestInteractionProfileBindings(XrInstance instance,
        const XrInteractionProfileSuggestedBinding *info) {
    CHECK(instance && info->interactionProfile && info->countSuggestedBindings == (profiles ? 6u : 4u));
    for (unsigned i = 0; i < info->countSuggestedBindings; ++i)
        CHECK(info->suggestedBindings[i].action && info->suggestedBindings[i].binding);
    // A runtime need not support every profile.
    return ++profiles == 2 ? XR_ERROR_PATH_UNSUPPORTED : XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL xrCreateReferenceSpace(XrSession session, const XrReferenceSpaceCreateInfo *info, XrSpace *out) {
    CHECK(session && info->referenceSpaceType == XR_REFERENCE_SPACE_TYPE_VIEW && info->poseInReferenceSpace.orientation.w == 1);
    *out = ID(XrSpace, 1);
    ++spaces;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL xrCreateActionSpace(XrSession session, const XrActionSpaceCreateInfo *info, XrSpace *out) {
    CHECK(session && info->action == ID(XrAction, 4) && info->poseInActionSpace.orientation.w == 1);
    *out = ID(XrSpace, info->subactionPath == 11 ? 2 : 3);
    ++spaces;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL xrAttachSessionActionSets(XrSession session, const XrSessionActionSetsAttachInfo *info) {
    CHECK(session && info->countActionSets == 1 && info->actionSets[0] == ID(XrActionSet, 20));
    return attachResult;
}
XRAPI_ATTR XrResult XRAPI_CALL xrSyncActions(XrSession session, const XrActionsSyncInfo *info) {
    CHECK(session && info->type == XR_TYPE_ACTIONS_SYNC_INFO && info->countActiveActionSets == 1);
    CHECK(info->activeActionSets[0].actionSet == ID(XrActionSet, 20));
    return syncResult;
}
XRAPI_ATTR XrResult XRAPI_CALL xrDestroyActionSet(XrActionSet set) {
    CHECK(set && !spaces && sets == 1);
    --sets;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL xrDestroySpace(XrSpace space) {
    CHECK(space && spaces);
    --spaces;
    return XR_SUCCESS;
}

void test_actions(XrTime time) {
    RypeXrActions actions = {0};
    XrFrameState frame = {0};
    frame.type = XR_TYPE_FRAME_STATE;
    frame.predictedDisplayTime = time;
    XrSession session = ID(XrSession, 7);
    XrInstance instance = ID(XrInstance, 9);
    XrSpace base = ID(XrSpace, 8);
    int32_t mask = -1;
    attachResult = XR_ERROR_ACTIONSETS_ALREADY_ATTACHED;
    CHECK(rype_xr_create(instance, session, &actions) == attachResult && !sets && !spaces);
    profiles = 0;
    attachResult = XR_SUCCESS;
    CHECK(rype_xr_create(instance, session, &actions) == XR_SUCCESS && profiles == 4 && spaces == 3);
    CHECK(read_grips(&actions, base, &frame, &mask) == XR_SUCCESS && mask == 3);
    syncResult = XR_SESSION_NOT_FOCUSED;
    CHECK(read_grips(&actions, base, &frame, &mask) == XR_SUCCESS && mask == 0);
    syncResult = XR_ERROR_SESSION_LOST;
    mask = 3;
    CHECK(read_grips(&actions, base, &frame, &mask) == syncResult && mask == 0);
    rype_xr_destroy(&actions);
    rype_xr_destroy(&actions);
    CHECK(!sets && !spaces && !actions.session);
}
