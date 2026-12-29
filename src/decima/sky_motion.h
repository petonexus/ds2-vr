// Stereo sky reprojection. The source camera is the one that drew that eye, after raster jitter.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include "decima/dlss.h"

namespace decima::sky {

struct Stereo {
    std::uint32_t serial;
    std::array<ProducedCamera, 2> eyes;  // left then right, as in the motion atlas
};

struct Transfer {
    dlss::Size drawn;
    // Three rows per eye. XYZ map a local pixel centre to the previous eye, W holds its vector scale.
    std::array<float, 24> rows;
    // For each eye, what the camera's own way adds to the rows, times the depth of a pixel. The fourth is not used.
    std::array<float, 8> closer;
    std::uint32_t serial;  // the frame it leads to
    // What each eye's picture spans, as tangents: left, right, bottom, top. Both with their own frame's jitter, as the motion
    // vectors have it. The depth of a pixel is `near_plane` over its distance: half of what the projection holds, whose own depth
    // runs from -1 to 1. Measured on the game's motion of still things while the camera walks: 0.03 texel off, against 12 without.
    struct View {
        std::array<float, 4> now, before;
        float near_plane;
        std::array<float, 3> rise{};  // how much its right, its up and its forward point to the sky
        double height = 0;            // of the eye in the world, in metres
    };
    std::array<View, 2> views{};
    // The frame before drew only the other eye, and the rows of this one's tile lead to that. How to get from there to this eye's own last
    // picture, two frames ago: rows and `closer` as above.
    struct Older {
        std::size_t tile;
        std::array<float, 12> rows;
        std::array<float, 4> closer;
        // `closer` of the tile without the way that the player walks: only the step from the other eye. For what goes with him.
        std::array<float, 4> beside;
    };
    std::optional<Older> older;
};

// The three rows of one eye as render::WarpEye::camera has them, the fourth of each times the depth of a pixel. `closer` holds half of the
// camera's own way. The motion vectors that DLSS and Hybrid 3x get still use that half; the mod's own frames measure with the whole.
inline std::array<float, 12> WholeWay(const Transfer& way, std::size_t eye) noexcept {
    std::array<float, 12> out{};
    for (std::size_t i = 0; i < 12; ++i) out[i] = i % 4 == 3 ? 2 * way.closer[eye * 4 + i / 4] : way.rows[eye * 12 + i];
    return out;
}

// What render::SkyMotion measures with: that half as ever, and the whole where an eye leads two frames back. The other eye was drawn in
// between, 6 cm away, so there the half left everything near with half of the step between the eyes as a movement of its own, twice.
inline std::array<float, 8> Closer(const Transfer& way) noexcept {
    auto out = way.closer;
    if (way.older) for (std::size_t i = 0; i < 4; ++i) out[way.older->tile * 4 + i] *= 2;
    return out;
}

inline std::optional<Transfer::Older> Older(const Transfer& way) noexcept {
    auto out = way.older;
    if (out) for (std::size_t i = 0; i < 4; ++i) out->closer[i] *= 2, out->beside[i] *= 2;
    return out;
}

std::optional<Stereo> Read(const EyeRecords& eyes, std::uint32_t serial) noexcept;
// How the camera of one tile (0 left) saw: its axes and place in the world, and the rest as in Transfer::View.
struct Sight {
    std::array<double, 3> right, up, forward, position;
    std::array<float, 4> spans;
    float near_plane;
};
std::optional<Sight> SightOf(const Stereo& eyes, std::size_t tile, dlss::Size drawn) noexcept;
// How far a camera may turn from one frame to the next and still see the same scene, as a cosine: 20 degrees for DLSS. The mod's own
// frames take 60: a camera that looks ahead of the head turns farther than the head does, and without the motion of a pair nothing can
// be made from it (S041: 40 of 100 pairs in a turn of 180 degrees/s that came in steps). ds2/own_cut.h finds the cuts below that.
constexpr double kOneScene = .94, kQuickLook = .5;
// Only the measured encoding is supported. Each scale converts a vector into a fraction of one eye at render resolution.
using VectorScale = std::array<float, 2>;
inline constexpr VectorScale kLeftScale{-.5f, .5f}, kRightScale{-1.f, .5f};
struct Motion {
    VectorScale left, right;
    bool inverted_depth, jittered, render_resolution;
};
std::optional<Transfer> Between(const Stereo& previous, const Stereo& current, dlss::Size drawn,
                                const Motion& motion, double alike = kOneScene) noexcept;
std::optional<Transfer> Between(const Stereo& previous, const Stereo& current, dlss::Size drawn,
                                const dlss::Constants& left, const dlss::Constants& right, double alike = kOneScene) noexcept;

}  // namespace decima::sky
