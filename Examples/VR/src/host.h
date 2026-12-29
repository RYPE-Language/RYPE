#pragma once
#include "actions.h"

#ifdef __cplusplus
extern "C" {
#endif
XrResult read_grips(const RypeXrActions *actions, XrSpace base,
                    const XrFrameState *frame, int32_t *mask);
#ifdef __cplusplus
}
#endif
