// The mod itself: everything it does in Death Stranding 2 starts in TheMod().start and ends in its stop.
#pragma once

#include <cstddef>

#include "core/live.h"

namespace ds2 {

const live::Mod& TheMod();

// What the session in the headset may ask, from a thread of its own. The tools have a longer list. False when nobody answers.
bool SessionCommand(const char* request, char* answer, std::size_t size);

}  // namespace ds2
