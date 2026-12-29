// Locomotion and approximate upper-body tracking in OpenXR axes and metres.
#pragma once

#include <array>
#include <optional>

#include "core/hand_smoothing.h"
#include "core/snap_turn.h"

namespace core {

struct BodyInput {
    bool focused = false;
    float move_x = 0, move_y = 0, turn_x = 0;
    bool move_active = false, turn_active = false;
    std::array<std::optional<Pose>, 2> grips;  // tracked poses, left then right
};

struct BodyArm {
    Vec3 shoulder;
    Vec3 elbow;
    Pose hand;
};

struct BodyPose {
    Pose world_from_tracking;
    Pose torso;
    std::array<std::optional<BodyArm>, 2> arms;
};

class Body {
public:
    // Pass all poses at the same display time. The tracking origin stays on its plane as the body walks or turns.
    BodyPose Update(double seconds, const Pose& tracking_head, const BodyInput& input);

private:
    Pose world_from_tracking_;
    SnapTurnState turn_;
    Vec3 tracking_forward_{0, 0, -1};
    std::optional<double> previous_seconds_;
    std::array<HandSmoother, 2> hands_{HandSmoother(kMediumSmoothing), HandSmoother(kMediumSmoothing)};
};

}  // namespace core
