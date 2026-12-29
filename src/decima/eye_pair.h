// A pair of views for one native camera sample, in OpenXR left/right order.
#pragma once

#include "core/eyes.h"
#include "core/projection.h"
#include "decima/view_source.h"

namespace decima {

struct EyeViews {
    ViewFrustum left, right;
};

// Both eye poses are relative to the current head. Fields of view are tangents, not radians. The eyes see from 5 cm on, for his hands.
// `own_near`: from where the game's own view does, so that nothing shows that it had left out.
std::optional<EyeViews> BuildEyePair(const ViewFrustum& head, const core::EyePair& eyes,
                                     const std::array<core::Frustum, 2>& fields, bool own_near = false) noexcept;

}  // namespace decima
