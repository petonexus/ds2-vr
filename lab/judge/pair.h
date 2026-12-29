// The judgement of a normal stereo pair: both eyes alive, different, moving, in the right order and level.
#pragma once

#include <optional>

#include "eyes.h"

namespace judge {

// Tangents of the half angles of each eye's view, to its own left and its own right. All positive.
struct Lens {
    double left_eye_left = 1, left_eye_right = 1, right_eye_left = 1, right_eye_right = 1;
};

struct PairRequest {
    const Eyes* now = nullptr;
    const Eyes* control = nullptr;   // a pair taken moments before, measured the same way and reported beside this one
    const Eyes* previous = nullptr;  // the same view some frames earlier, while the head or the world moved
    std::optional<Lens> lens;        // without it, equal lenses centred on each eye
};

Verdict JudgePair(const PairRequest& request);

}  // namespace judge
