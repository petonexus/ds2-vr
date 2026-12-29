// The feet of a player who climbs a wall by a rope with the game's walking steps.
//
// Up a slope the game keeps the player walking however steep it is, while the way down turns to the wall.
// Its capsule rests on the rock and the steps go on over a level floor that is not there. Here they go up the rock instead: the
// ball of each boot stands on it, the knees bend toward it, and a step ahead becomes a step up. The hips, the trunk and the view
// stay where they are.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/arm_ik.h"
#include "decima/arm_pose.h"
#include "decima/rope_release.h"

namespace ds2 {

// The rock before the player, in model space.
struct Wall {
    core::Vec3 normal;  // out of it, one metre long
    float root = 0;     // metres along that from the rock to where the body stands
    float part = 1;     // how far the feet have come to it, from 0 to 1
};

float Steepness(core::Vec3 normal) noexcept;  // in degrees: 0 for a floor, 90 for an upright wall

// The wall that the player climbs by a rope, from what the rope finds around him. It takes a wall ahead and nothing to stand on.
// It holds the wall in the world, so that it stays put when the body turns, and goes on past the edge that the rope no longer sees.
class WallFeet {
public:
    // Once for each pose. `walks` is the game's mode 0, where it takes the walking steps. In the other modes it sets the feet itself.
    std::optional<Wall> Follow(const decima::RopeFaces& seen, const decima::BodyFrame& body, bool walks, std::uint64_t now) noexcept;
    // For a pose in which the player or the rope could not be read: the last answer, for a tenth of a second.
    std::optional<Wall> Last(std::uint64_t now) const noexcept { return now - at_ <= 100 ? last_ : std::nullopt; }
    bool climbs() const noexcept { return climbs_; }
    bool idle() const noexcept { return !climbs_ && !(part_ > 0); }

private:
    std::optional<decima::RopeFace> face_;  // the last one seen
    core::Vec3 normal_{};  // in the world, smoothed over rough rock, and so is the distance to it
    float root_ = 0, sure_ = 0, part_ = 0;
    bool known_ = false, climbs_ = false;
    std::uint64_t at_ = 0;
    std::array<double, 3> stood_{};  // where the body was then
    std::optional<Wall> last_;
};

struct WallStep {
    core::Vec3 ankle;
    core::Vec3 knee;   // which way it bends, from the line between the hip and the ankle
    core::Quat foot;   // from the turn that the animation gives it
    float part = 0;    // how much of all this to take
};
// One leg on that wall, under hips that have moved by `move`. `rest` is that move under a head that is level and at rest: the boots
// stand by it, so that a nod or a squat bends the knees and leaves them on their spots. The bones are as long as they are drawn.
// Nothing on ground that a person walks on, with the back or a side to the wall, or where a leg does not reach it.
std::optional<WallStep> StepOnWall(const Wall& wall, const decima::ArmPoseSample::Legs& native, core::Vec3 rest, core::Vec3 move,
                                   std::size_t side, float thigh, float shin) noexcept;

}  // namespace ds2
