// The room the lab programs share.
#pragma once

#include <vector>

#include "scene.h"
#include "xr/touch_input.h"

namespace lab {

// A floor of tiles, a wall of posts at 1 m steps and a few crates, so distance and scale can be judged by eye.
std::vector<Box> Room();
// Each hand is a small block with a thin rod along the aim, green while the trigger is pulled.
void AddHands(const xr::ControllerFrame& controllers, std::vector<Box>& boxes);
// Add just the aiming rod when the hand itself is rendered by the body.
void AddAim(const core::Pose& aim, bool pulled, std::vector<Box>& boxes);

}  // namespace lab
