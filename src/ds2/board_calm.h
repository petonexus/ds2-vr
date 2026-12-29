// The body of a rider on the board, held still under his eyes. The game throws the rider out to the inside of every bend, the hips by
// half a metre and more, while the eyes keep their place over the board. A trunk that starts at those hips and ends under the head
// leans across the view, and brings the collar and the backpack up to the face. In the headset session of 23 December 2026 (2:56) the
// fifth of that lean which had been left did so in the first bend. So the trunk stands upright under the head for as long as the ride
// lasts, as on foot, and the legs reach from there to the feet, which stay on the board.
#pragma once

#include "ds2/body_lift.h"

namespace ds2 {

class BoardCalm {
public:
    // Once per pose: where the hips go and the knees point, for LiftBody. It comes in as the rider gets on, and goes out as he gets
    // off while the body of a player on foot comes in. `head` is in the axes of the anchor and from its eyes. Nothing without named
    // legs, and nothing of it stays when the pose is not a rider's.
    RiderHold Follow(const decima::ArmPoseSample& native, const ArmAnchor& anchor, const core::Pose& head, bool on_board, float ms) noexcept;

private:
    float part_ = 0, stays_ = 0;            // how much of it is done, and how much of that is left since he got off
    std::array<core::Vec3, 2> knees_{};     // which way they pointed when he last rode upright
};

}  // namespace ds2
