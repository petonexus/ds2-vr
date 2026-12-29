// What EyeBuild (render/eye_build.h) has to know about a frame of the game. Apart from it, for those that only pass it on.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/limb_moves.h"

namespace render {

// How one eye saw a frame. Spans are tangents: left, right, bottom, top.
struct BuildEye {
    std::array<float, 4> drawn{}, shown{};  // with the shift of its frame inside a pixel, and without
    std::array<double, 3> right{}, up{}, forward{}, position{};  // in the world, metres
    float near_plane = 0;                   // over the distance is the depth
};

struct BuildFrame {
    std::array<BuildEye, 2> eyes{};    // left first. Of an eye that was not drawn too, where it would have been
    std::array<bool, 2> drawn{true, true};  // a single one stands in the left half of everything the game wrote
    // Where the motion of each drawn eye leads, and how long before this frame that was.
    struct Lead {
        BuildEye eye{};
        double seconds = 0;
    };
    std::array<std::optional<Lead>, 2> leads{};  // none: nobody knows how things moved
    core::LimbsPosed limbs{};  // where his arms are in it. What is on them goes with them, and nobody has to guess that
    std::array<std::array<float, 4>, 2> parts{};  // what a larger DLSS makes of each eye, of one that was not drawn too: left, top, width, height, as shares
    bool paired = false;  // both eyes were drawn, now and in the frame before: the game's own motion leads from each to itself
    std::uint32_t serial = 0;  // the game's count of frames
    double seconds = 0;        // when it was drawn
};

}  // namespace render
