// The hand or the gun before the right eye leaves no hole in the clouds of the left one, and the clouds' first pass sees through
// the lens of the pair (`clouds.lens`, off at first: unseen in the game).
#pragma once

#include <atomic>

#include "core/live.h"

namespace ds2 {

// While a pair is drawn the right eye's clouds are traced past whatever stands before it. Without the function in this build
// the game's own constants stay, and the log says so.
void HookCloudReach(const live::Host& host, const std::atomic<bool>& pair_active);

}  // namespace ds2
