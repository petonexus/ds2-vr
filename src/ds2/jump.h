// The game's own jump in first person: its own gate runs with SUBJECT_CAMERA down while the mod steers the player's camera.
#pragma once

#include <string>

#include "core/live.h"

namespace ds2 {

// Hooks the jump plugin's gate once per run, where this build has it; the log names it when it does not.
void StartJump(const live::Host& host);
void StopJump();
std::string JumpObservation();

}  // namespace ds2
