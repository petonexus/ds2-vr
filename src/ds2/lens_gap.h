// What the lens check saw. A zoom, a change of planes and a stretched picture all fail it alike, and the words of the reason
// cannot tell them apart.
#pragma once

#include <cstdio>
#include <string>

#include "decima/view_source.h"

namespace ds2 {

// The first lens against the native one: the ratio of each edge, the planes and the projection mode.
inline std::string DescribeLensGap(const decima::ViewFrustum& native, const decima::ViewFrustum& first) {
    const auto ratio = [](float now, float then) { return then != 0 ? static_cast<double>(now) / then : 0.; };
    // The check lets an edge differ by a ten-thousandth and the planes by nothing, so show enough digits to see either.
    char text[200];
    std::snprintf(text, sizeof text, "zoom %.6f edges l%.6f t%.6f b%.6f near %.9g to %.9g far %.9g to %.9g mode %d to %d",
                  ratio(native.right, first.right), ratio(native.left, first.left), ratio(native.top, first.top),
                  ratio(native.bottom, first.bottom), first.near_plane, native.near_plane, first.far_plane, native.far_plane,
                  first.projection_mode, native.projection_mode);
    return text;
}

}  // namespace ds2
