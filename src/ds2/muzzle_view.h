// A native muzzle observation is reusable only with the same player, item and tracked hand.
#pragma once

#include <cstdint>
#include <optional>

#include "core/gun_hand.h"
#include "decima/arm_pose.h"
#include "decima/gun_aim.h"

namespace ds2 {

struct GunGrip {
    std::uint64_t tick = 0;
    decima::Gun gun{};
    core::Pose model{};  // right controller in the solved model's axes, even when the arm itself ran out of reach
    bool supported = false;
    core::Quat controller{};  // the raw right controller in the same axes: what the headset draws from, never steered
    bool reached = true;      // the arm took the wrist all the way there
};

// Only geometry and public model numbers cross into the renderer.
struct MuzzleReading {
    std::uint64_t input, sampled;
    std::uint16_t id;
    bool supported;
    core::BarrelLine line;
    std::uint64_t used = 0;
};

class MuzzleView {
public:
    bool Observe(std::uint64_t now, std::uintptr_t player, const GunGrip& hand, const decima::BodyFrame& body,
                 const decima::BodyFrame& muzzle);
    std::optional<MuzzleReading> Read(std::uint64_t now, std::uintptr_t player, const GunGrip& hand,
                                      std::uint16_t xr_weapon) const;

private:
    std::uintptr_t player_ = 0, weapon_ = 0;
    MuzzleReading sample_{};
};

}  // namespace ds2
