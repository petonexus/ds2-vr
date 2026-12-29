// The player's hands on an edge that the game would climb onto. The game says where the edge is while it offers the climb, and
// the edge stays in the world while the body goes up. A hand that holds it is drawn there.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "core/json.h"
#include "core/ledge_pull.h"
#include "decima/arm_pose.h"
#include "decima/hand_state.h"
#include "decima/ride_offer.h"
#include "ds2/arm_retarget.h"
#include "ds2/bar_hands.h"

namespace ds2 {

std::optional<decima::StepUp> StepUpBefore(std::uintptr_t player);  // what the game offers now, or would without the weapon
// How far the fingers of a hand on an edge point up instead of ahead, in radians, by the metres from the eyes up to that edge.
float HookedBy(float above_eyes);

class LedgeHands {
public:
    // One evaluation of the arms after another. `grips` are the controllers in the frame of `anchor`, and `holding` the hands
    // that are on the edge, the left one in bit 0: those keep the place that they took.
    void Follow(const std::optional<decima::StepUp>& offer, const std::optional<decima::HandState>& held, const decima::BodyFrame& body,
                const ArmAnchor& anchor, const GripPoses& grips, unsigned holding, std::uint64_t now) noexcept;
    // Where a controller would be whose glove lies on the edge. For a moment longer than the edge is said, so that a hand glides off.
    const Handles& handles() const { return handles_; }
    const std::optional<core::Ledge>& ledge() const { return ledge_; }
    void Say(core::Json& controls) const;  // into the reply to an arms sample
    std::string Report() const;

private:
    std::optional<decima::StepUp> edge_;
    std::uint64_t seen_ = 0;  // when the game last stood by it
    std::array<std::optional<std::array<double, 3>>, 2> places_{};  // in the world
    std::optional<core::Ledge> ledge_;
    Handles handles_{};
    std::array<std::optional<float>, 2> off_{};  // metres from each controller to the edge
    unsigned holding_ = 0;
    std::optional<float> above_;                 // and from the root of the body up to it, when the climb was last offered
};

}  // namespace ds2
