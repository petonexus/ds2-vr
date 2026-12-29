// The last bar of a ladder. The game takes the player off the top straight ahead, or over an edge that is well above the ladder's end.
// Where rock stands before the end it does neither and shows the button for a jump. The hands take that one by themselves
// (core/ladder_top.h), and hear from here that the game has said no. The live switch `ladder.top` at 0 leaves the jump to the button,
// and at 2 the way straight ahead is refused everywhere, for a trial at a ladder without rock.
#pragma once

#include <cstdint>
#include <string>

#include "core/live.h"

namespace ds2 {

void StartLadderTop(const live::Host& host);
void StopLadderTop();
bool LadderTopRefused(std::uint64_t now);  // a moment ago
std::string LadderTopReport();  // what the game said at the last end of a ladder

}  // namespace ds2
