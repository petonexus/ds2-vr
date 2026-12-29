// Visual cues for a hip reload. All poses here are in the same tracking space as the submitted eyes.
#pragma once

#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace core {

struct Magazines {
    std::uint64_t pickup = 0;
    bool long_gun = false;
    std::optional<Pose> fresh, empty;
};

// As they were `part` of the way from one pair of pictures to the next, for a picture made between them. What only the newest has stays as it is.
Magazines Between(const Magazines& before, const Magazines& newest, float part);

struct MagazineMotion {
    std::uint64_t pickup = 0, drop = 0, seat = 0;
    bool ready = false;
    std::optional<Pose> origin, last;

    Magazines Sample(std::uint64_t now, bool long_gun, const Pose& left, const Pose& right);
};

}  // namespace core
