#include "ds2/strap_hands.h"

#include <algorithm>
#include <cstddef>

#include "core/arm_ik.h"
#include "core/cargo_hold.h"
#include "ds2/bar_hands.h"

namespace ds2 {
namespace {

// The animation needs a moment to bring its hands up, and may take them down again. In S072 / 004 its wrists rose from
// 0.92 and 1.00 m to 1.22 and 1.24 m, under shoulders that are 1.31 to 1.37 m high. So on the strap a wrist is about 12 cm under
// its shoulder, and one that hangs 33 cm and more.
constexpr float kUnderShoulder = .22f, kFromShoulder = .40f;

core::Pose Between(const core::Pose& a, const core::Pose& b, float part) {
    return {core::Between(a.orientation, b.orientation, part), a.position + (b.position - a.position) * part};
}

std::optional<core::Pose> OnStrap(const decima::ArmPoseSample& pose, const ArmAnchor& anchor, std::size_t side) {
    const auto arm = pose.joints[3 * side + 2].model - pose.joints[3 * side].model;
    const bool up = core::Dot(arm, anchor.up) > -kUnderShoulder && core::Length(arm) < kFromShoulder;
    return up ? AnimatedGrip(pose, anchor, side) : std::nullopt;
}

}  // namespace

void StrapHands::Follow(const decima::ArmPoseSample& pose, const ArmAnchor& anchor, const std::optional<Torso>& torso,
                        const GripPoses& drawn, unsigned holding, float elapsed) noexcept {
    constexpr float kGlideMs = 150, kLeavesMs = 200;
    // The chest's own way from the animation to where it is drawn, in the axes of the eyes.
    const core::Pose eyes{core::FromAxes(anchor.right, anchor.up, anchor.back), anchor.eyes};
    core::Pose chest;
    if (torso) {
        const auto& move = torso->spine.back();
        chest = core::Placed(core::Inverse(eyes), core::Placed({move.rotation, core::Apply(move, {})}, eyes));
    }
    handles_ = {};
    for (std::size_t side = 0; side < hands_.size(); ++side) {
        auto& hand = hands_[side];
        if (!drawn[side]) {
            hand.reset();
            continue;
        }
        if (holding >> side & 1) {
            if (!hand) {
                const auto at = core::Placed(core::Inverse(chest), *drawn[side]);
                hand = Hand{at, at};
            }
            hand->left = 0;
            if (const auto strap = OnStrap(pose, anchor, side)) {
                hand->part = std::min(1.f, hand->part + elapsed / kGlideMs);
                hand->last = Between(hand->from, *strap, hand->part);
            } else {
                hand->from = hand->last;
                hand->part = 0;
            }
        } else if (hand && (hand->left += std::max(elapsed, 1.f)) > kLeavesMs) hand.reset();
        if (hand) handles_[side] = core::Placed(chest, hand->last);
    }
}

}  // namespace ds2
