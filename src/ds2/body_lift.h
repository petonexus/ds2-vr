// The body of the player on foot, made to the height of the eyes. The view stands where the player likes it, and the body
// follows: a body that keeps the game's size under higher eyes ends in a long neck, with the shoulders far below.
//
// People of any height have their shoulder joints about 25 cm under the eyes. So the legs and the waist get longer until the
// shoulders reach that place, the hips stand under the neck, and the feet stay where the animation puts them. A crouch bends the
// same longer legs and never squeezes the trunk. The arms, the hands and the chest keep their size: the hands are the
// player's own, and what they hold is made to the size of the world.
#pragma once

#include <array>
#include <optional>

#include "core/arm_ik.h"
#include "decima/arm_pose.h"
#include "ds2/arm_torso.h"
#include "ds2/ladder_lean.h"
#include "ds2/wall_feet.h"

namespace ds2 {

// Metres that the legs and the waist gain for eyes this high over the ground when standing. Negative for lower eyes. Shoulders that
// the player wants lower under the same eyes (ArmAnchor) take as much off again.
struct BodySize {
    float legs = 0, waist = 0;
};
BodySize SizeFor(float standing_eyes, float shoulders_lower = 0) noexcept;

struct BodyLift {
    decima::LowerMoves lower;                               // the hips and both legs
    std::array<core::Vec3, decima::kSpineJoints> spine{};   // how far each joint of the trunk goes, none of them turned
    core::Vec3 chest() const { return spine.back(); }       // and the arms, the neck and the head with the last one
};
// What holds a rider of the board under his eyes (ds2/board_calm.h): how far his hips go before anything else, and which way his
// knees point, of length one. `part` is how much the knees have of it.
struct RiderHold {
    core::Vec3 hips;
    std::array<core::Vec3, 2> knees{};
    float part = 0;
};
// A driver whose eyes are set lower than his own trunk is long: he sits that much deeper, or a bend shows him the inside of his neck.
RiderHold LowSeat(const decima::ArmPoseSample& native, const ArmAnchor& anchor, BodySize size) noexcept;
// Which way the animation bends a knee, of length one: ahead of a straight leg. `leg` is hip, knee and ankle.
core::Vec3 KneeWay(const std::array<core::Vec3, 3>& leg, core::Vec3 ahead) noexcept;

// `head` is in the axes of the anchor and from its eyes, as for StandUnderHead. `part` is how much of it to do, from 0 to 1.
// Nothing without named legs. On a `wall` the feet leave the place that the animation has for them, and nothing else does. The
// hips keep off the `rungs` of a ladder. A `rider` starts from the hips that his hold gives him, with the whole trunk, and what comes
// back has both.
std::optional<BodyLift> LiftBody(const decima::ArmPoseSample& native, const ArmAnchor& anchor, const core::Pose& head,
                                 BodySize size, float part, const std::optional<Wall>& wall = {},
                                 const std::optional<Rungs>& rungs = {}, const RiderHold& rider = {}) noexcept;
// The same pose with its trunk and arms lifted. What is solved for it goes through FromNative before it is written.
decima::ArmPoseSample Lifted(decima::ArmPoseSample native, const BodyLift& lift) noexcept;
core::RigidMove FromNative(core::RigidMove solved, core::Vec3 lifted) noexcept;
Torso FromNative(Torso solved, const BodyLift& lift) noexcept;

// The game's camera rides on the animated head, and the head goes up with the chest. Without this part taken off, the view takes a
// taller body for a taller stance and a crouch for standing. It belongs to the last pose of the player's model and lasts until
// the next one, however long that takes: a menu keeps both. Any thread may ask.
void NoteCameraLift(float metres) noexcept;
float CameraLift() noexcept;

}  // namespace ds2
