// The judgement of a frame drawn on purpose with no distance between the eyes and equal lenses: both pictures must match.
#pragma once

#include "eyes.h"

namespace judge {

struct SameRequest {
    const Eyes* now = nullptr;
    // Two pictures of the SAME eye at two moments (as `left` and `right`): how much the scene moves by itself. A left and a
    // right picture would hold the very difference this judgement looks for, and hide it.
    const Eyes* control = nullptr;
};

Verdict JudgeSame(const SameRequest& request);

}  // namespace judge
