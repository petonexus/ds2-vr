// Aligns the headset's tracking space with a player anchor in the game world.
#pragma once

#include "core/eyes.h"

namespace core {

// Both arguments describe the same neutral head pose in their respective spaces.
// Keep that reference in tracking space while the player's world anchor moves.
Pose TrackingToWorld(const Pose& world_from_neutral_head, const Pose& tracking_from_neutral_head);

// Moves a pose or a pair of eye poses through the same rigid transform.
Pose TransformPose(const Pose& transform, const Pose& pose);
EyePair TransformEyes(const Pose& transform, const EyePair& eyes);

}  // namespace core
