// What both judgements ask first, before they look at any detail.
#pragma once

#include <initializer_list>
#include <optional>

#include "picture.h"
#include "verdict.h"

namespace judge {

struct Eyes {
    Picture left, right;
};

// An eye whose mean brightness (0 to 255) is below this shows nothing.
constexpr double kBlack = 3.0;

// Unknown when a picture is unreadable, too small for any measure, or not the size of the others. `others` may hold
// null pointers. Adds the size to `metrics`.
std::optional<Verdict> CheckSizes(const Eyes& now, std::initializer_list<const Eyes*> others, Json& metrics);

// One black eye fails, two dark eyes are unknown: a black pair matches itself and proves nothing.
// Adds both brightnesses to `metrics`.
std::optional<Verdict> CheckBrightness(double left, double right, Json& metrics);

}  // namespace judge
