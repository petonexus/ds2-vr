// The rider's hands on the handlebar of the motorcycle. The game's own riding animation has both hands on it, in the very
// evaluation that poses the arms. A hand that the player keeps on the bar is drawn as that one.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "core/json.h"
#include "core/pose.h"
#include "decima/bike_bars.h"
#include "decima/hand_state.h"
#include "ds2/arm_sample_trial.h"
#include "ds2/arm_torso.h"

namespace ds2 {

using Handles = std::array<std::optional<core::Pose>, 2>;  // left, right: a controller on each handle, as the session says a grip

// The controller whose glove would lie just as the animation has this hand. Nothing without the joints of its fingers.
std::optional<core::Pose> AnimatedGrip(const decima::ArmPoseSample& pose, const ArmAnchor& anchor, std::size_t side) noexcept;

// The handles that a hand can take now, one evaluation after another.
class BarHands {
public:
    // `camera` is the set of the ride's camera. A hand with a piece or a weapon in it has no handle, and neither has one that
    // the weapon's animation takes off the bar.
    void Follow(const decima::ArmPoseSample& pose, const ArmAnchor& anchor, const std::optional<decima::HandState>& held,
                unsigned camera, std::uint64_t now) noexcept;
    const Handles& handles() const { return handles_; }

private:
    Handles handles_;
    std::array<std::optional<core::Vec3>, 2> riding_;  // in the model: where the animation last had each hand without a weapon
    std::array<std::uint64_t, 2> seen_{};              // when the animation last showed each of them
};

struct LocalBars {
    const void* bike;
    decima::BikeBars::Sample sample;
};

// What the reply to an arms sample says of a wheeled ride: which one it is under this camera set, and where its controls are.
void SayRide(core::Json& controls, unsigned camera, const std::optional<core::Vec3>& lever, const Handles& handles);

// One evaluation on the motorcycle, for the report of a test: the drawn hands against the bar of the same moment. `rider` is the
// player's root.
void NoteBars(std::uint64_t now, const decima::BodyFrame& rider, const decima::ArmPoseSample& pose, const ArmAnchor& anchor,
              const Handles& handles, const ArmSampleTrial& trial);
std::string BarFrames(std::uint64_t after);  // the frames after that number, oldest first
std::string BarSummary();                    // of this ride, for `vr status`

}  // namespace ds2
