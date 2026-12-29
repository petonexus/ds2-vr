// The player's gloves on the straps of the backpack. While he holds both, the game's own animation has its hands on them. A glove
// that the session keeps there (core/strap_glove.h) lies as that hand does, on the chest as the mod draws it.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/pose.h"
#include "decima/arm_pose.h"
#include "ds2/arm_retarget.h"
#include "ds2/arm_torso.h"

namespace ds2 {

class StrapHands {
public:
    // One evaluation of the arms after another. `pose` stands as the animation has it, `torso` is where the mod takes the chest,
    // `drawn` are the controllers, and `holding` the hands on a strap, the left one in bit 0. A hand stops where it closed, goes
    // to the animation's as soon as that one is up at the chest, and stays where that one was last if it goes away again.
    void Follow(const decima::ArmPoseSample& pose, const ArmAnchor& anchor, const std::optional<Torso>& torso, const GripPoses& drawn,
                unsigned holding, float elapsed) noexcept;
    // Where the controllers would be for these gloves. For a moment longer than the hand holds, so that it glides off.
    const GripPoses& handles() const { return handles_; }

private:
    struct Hand {
        core::Pose from, last;  // on the chest as the animation has it, from the eyes
        float part = 0;         // from the one place to the animation's hand
        float left = 0;         // milliseconds since it let go
    };
    std::array<std::optional<Hand>, 2> hands_;
    GripPoses handles_{};
};

}  // namespace ds2
