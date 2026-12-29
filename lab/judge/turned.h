// The judgement of a turn of the head: far things stay where they are in the world, in each eye.
#pragma once

#include "eyes.h"
#include "pair.h"

namespace judge {

struct TurnRequest {
    const Eyes* now = nullptr;
    const Eyes* before = nullptr;  // the same eyes before the head turned
    Lens lens;
    double yaw = 0;   // degrees the head turned from `before` to `now`, to the left
    double up = 0;    // tangents of the half angles above and below, the same for both eyes; 0 for square pixels
    double down = 0;  // around the middle row
};

// Far things are the sky and what lies at the horizon: the upper half of each picture, where nothing near is seen while
// the head is level. In each eye they must turn with the world by the head's turn, the sky as much as the far ground. Each
// patch is found again by the turn that carries it there, so its stretch and its slant on the way are part of the match.
Verdict JudgeTurn(const TurnRequest& request);

}  // namespace judge
