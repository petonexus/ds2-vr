// Rain lays a haze over the whole view, which on a dark day hides the ground before the feet. Two eyes get a thin one. Issue 63.
#pragma once

#include "core/live.h"

namespace ds2 {

// The haze is thin only while both eyes are drawn. In the game's own flat picture it is the game's.
void StartRainHaze(const live::Host& host);

}  // namespace ds2
