// Geometry for the game's FidelityFX upscaler. This consumes decoded values, never a pointer to a driver descriptor.
#pragma once

#include "decima/sky_motion.h"

namespace decima::fsr {

// Nonzero draw and context generation belong to the same render submission. Increment generation even on handle reuse.
// No defaults that silently assert a driver format. Verify all of these before asking to split a dispatch.
struct Frame {
    std::uint64_t draw, generation;
    sky::Stereo camera;
    dlss::Size drawn, shown;
    std::array<float, 2> jitter_pixels;
    sky::VectorScale motion_pixels;  // whole source atlas, in render pixels
    bool inverted_depth, jittered_vectors, render_resolution_vectors, reset;
};

struct Eye {
    dlss::Tile tile;  // colour, depth, motion and masks must be local copies of the same tile
    sky::VectorScale motion_pixels;
    std::array<float, 2> jitter_pixels;
};

struct Dispatch {
    Eye left, right;
    bool reset;
    std::optional<sky::Transfer> guides;  // both depth and motion for exactly this draw, before either dispatch
};

// One per original upscaler context, owned on the render thread. Its two private histories advance together.
// Prepare all local inputs and both private outputs first. Publish neither tile or guide on any failure.
class Pair {
public:
    std::optional<Dispatch> Begin(const Frame& frame) noexcept;
    bool Complete(std::uint64_t draw, bool left, bool right) noexcept;
    void Forget() noexcept { before_.reset(); pending_.reset(); }

private:
    std::optional<Frame> before_, pending_;
};

}  // namespace decima::fsr
