// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <atomic>

#include "core/live.h"

namespace ds2 {

// Gives the second eye places of its own for the bent shapes of grass and bushes, so that these plants say there too how far they
// moved, and the first eye's stay as the game makes them. False: the places are not found, and the game goes on as it is.
bool HookLeafSway(const live::Host& host, const std::atomic<bool>& pair_active);

}  // namespace ds2
