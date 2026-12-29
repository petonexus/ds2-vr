#pragma once

#include <array>
#include <optional>

#include "core/arm_ik.h"
#include "decima/arm_pose.h"
#include "ds2/arm_torso.h"

namespace ds2 {

// Left, right, in OpenXR axes from the neutral headset. A missing pose means that hand cannot be driven this frame.
using GripPoses = std::array<std::optional<core::Pose>, 2>;

// A controller's grip from the wrist of the hand around it: along the fingers, and off the palm.
inline constexpr float kPalmAlong = .08f, kPalmOff = .03f;

struct RetargetedArm {
    core::Vec3 shoulder;   // of the body. Whether a hand is within the arm's own reach is measured from here.
    core::ArmIkResult ik;  // Model-space points, and rigid moves from the animation. The bones keep their length.
    core::Vec3 glide{};    // the solver's additional shoulder shift, independent of the chest
    core::Vec3 away{};     // from the shoulder to where the drawn arm begins, for a hand that it cannot reach
    std::optional<core::Quat> socket_turn{};  // the clavicle's share of a close, low or overhead reach
    core::Vec3 rider_glide{};  // only a high reach can lift a board sleeve along with the arm
    float missed = 0;  // metres between the hand and a wrist that did not follow it, as with a controller put down
    core::Vec3 short_by{};  // the same as a way: from the controller to the palm that is drawn
};
using RetargetedArms = std::array<std::optional<RetargetedArm>, 2>;

// The board's view sits high and forward of the animated rider. The hands share an origin closer to the rider's neck.
ArmAnchor BoardGripAnchor(const decima::ArmPoseSample& native, ArmAnchor anchor, const Torso& torso, float part) noexcept;

// On the board, aim each sleeve from the root carried with a high reach.
// An ordinary grip still uses the player's riding posture.
void AimBoardSleeves(const decima::ArmPoseSample& native, const Torso& torso, RetargetedArms& arms) noexcept;

// What the gun asks of the left elbow while that hand holds its barrel. The hand stays where it is for both.
struct ElbowTurn {
    float swing = 0;  // about the line from the shoulder to the wrist, in radians
    float hangs = 0;  // 1 hangs as it would by itself, whatever the roll of the hand says: that roll is the gun's
};

// Puts each palm where its controller is. Pass only a current native sample. No arm moves while the anchor is farther
// from the shoulders than a head can be, as it is in third person, and an invalid side keeps its animation. The
// shoulders are where the trunk carries them, and an arm that is too short for the hand leaves its shoulder towards it, so the
// glove is where the hand is. Nothing is drawn longer. What the player does with the hands is read from the controllers
// and never from here. The elbows hang by themselves, going out and up as a controller rolls palm-down and in and down as it rolls palm-up. With the palm turned down they also rise
// towards the line of the hand, the only sign of a raised elbow that tracking gives.
// A left grip supporting a firearm moves with the right wrist if that wrist does not follow its own grip.
// The right hand on the truck's lever takes its shoulder along all the way, and not in part.
RetargetedArms ReachGrips(const decima::ArmPoseSample& native, const ArmAnchor& anchor, const GripPoses& grips,
                          const std::optional<Torso>& torso = {}, bool supporting_firearm = false,
                          std::array<bool, 2> tracked_wrists = {}, bool on_lever = false, ElbowTurn left_elbow = {}) noexcept;

}  // namespace ds2
