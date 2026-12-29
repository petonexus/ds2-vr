// Which pose of his arms a picture shows, read from the depth that the game wrote for it: at each place where the wrist may be, how far before it the
// skin lies (core::LimbTies). It goes on for as long as an eye is made, so that a wrong answer shows in the report.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <optional>
#include <string>

#include "core/limb_moves.h"
#include "render/build_frame.h"
#include "render/sky_motion.h"

namespace ds2 {

// One pixel of an arm in an eye that the game drew, and that eye in the picture before.
struct LimbPoint {
    render::BuildEye eye{}, before{};
    core::LimbMoves moves{};       // from this picture to the one before, seen from `eye`
    std::array<float, 2> at{};     // the middle of the pixel, as a share of the eye's picture
    std::array<float, 2> size{};   // of that picture, in pixels
};
// How many pixels the known move is off from the game's own motion. Nothing for a pixel that does not show the arm. `motion` is as the game writes it
// for the left half.
std::optional<float> MissOf(const LimbPoint& point, float depth, std::array<float, 2> motion);

class LimbCheck {
public:
    // On the thread that shows the picture, before its other eye is made. The card must keep this object until it has finished with `list`.
    // Says something once the answer changes.
    std::optional<std::string> Look(ID3D12GraphicsCommandList* list, const render::PairMotion& depth, const render::BuildFrame& frame);

private:
    static constexpr std::size_t kBehind = 16;  // pictures that the card may be behind
    static constexpr std::size_t kWrists = 2 * core::kLimbTies.size(), kPoints = 2 * 3, kPlaces = kWrists + 2 * kPoints;
    struct Asked {
        std::array<std::optional<LimbPoint>, kPoints> points{};  // of each arm: the middle of the forearm, the wrist, the knuckles
        std::array<float, kWrists> wrist{};  // metres to it, along the view. 0: it is outside of the picture
        std::array<float, 2> apart{};        // of each arm: metres between its choices. 0: nothing was asked
        float near_plane = 0;
    };
    Microsoft::WRL::ComPtr<ID3D12Resource> read_;
    std::array<Asked, kBehind> asked_{};
    std::size_t turn_ = 0;
    std::optional<std::size_t> told_;
};

std::optional<core::LimbTie> TieOfLimbs();  // from any thread
std::string LimbsReport();                  // from any thread
std::uint32_t UnevenPictures();

}  // namespace ds2
