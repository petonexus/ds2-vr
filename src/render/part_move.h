#pragma once

#include <array>

namespace render {

// How the motion of a part of an eye leads into another part of it (part_motion.h). Across and down: what a motion vector of the eye is multiplied by,
// and what is added, at the part's corner and for each pixel away from it.
struct PartMove {
    std::array<float, 2> times{1, 1}, from{}, across{};
};

}  // namespace render
