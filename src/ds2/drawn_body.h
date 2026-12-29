// The body as it is drawn in this pose, for what the hands do with cargo: the palms of the gloves, and the limbs that carry small
// pieces. All in the player's model.
#pragma once

#include "core/cargo_place.h"
#include "core/limb_moves.h"
#include "decima/arm_pose.h"
#include "ds2/arm_retarget.h"

namespace ds2 {

struct HandsNow;

// `at` is the middle of the palm. Nothing without the native knuckles, which say how the hand lies.
std::optional<core::PalmNow> DrawnPalm(const decima::ArmPoseSample& native, const RetargetedArm& arm, std::size_t side, core::Vec3 at);
// `right` is the trunk's.
core::Limbs DrawnLimbs(const RetargetedArms& arms, core::Vec3 right);

// Where his arms are in each picture, for the eye that the mod makes (core/limb_moves.h).
// The hand reached its controller, or nearly: only then does the pose say where the arm is.
bool LimbIsKnown(const HandsNow& hands, std::size_t side);
core::BodyPlace PlaceOf(const decima::BodyFrame& body);
// From the thread that poses them, after each update of the player's model. Null: no tracked hand posed it.
void NoteLimbs(const void* model, const std::optional<decima::ArmJointMap>& map, const HandsNow* hands, const std::optional<decima::BodyFrame>& body);
void NumberLimbs(std::uint32_t serial);           // the render thread, as a picture gets its number
core::LimbsPosed LimbsOf(std::uint32_t serial);   // from any thread. None until the pictures' own depth said which pose they show (ds2/limb_check.h)
core::LimbsPosed LimbsOf(std::uint32_t serial, core::LimbTie tie);

}  // namespace ds2
