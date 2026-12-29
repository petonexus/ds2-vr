// The game's signs from the wrist wheel (issue 184). The game fills its own list of signs and says of each whether it may be put down
// where he stands, the wheel shows them, and the chosen one is requested as the game's own press does it. No button is pressed and the
// game's list never opens. `set idea.sign 0` turns it off.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/gear_list.h"
#include "decima/hand_state.h"

namespace live { struct Host; }

namespace ds2 {

void StartSigns(const live::Host& host);
void StopSigns();
// Whether the wheel has a row for them now: it is on, and the game would let him open its own list.
bool SignsOffered(const decima::HandState& hands);
// One page of them, from a look at the list that is a second old at most. Nothing while the game has not answered yet.
std::optional<core::GearList> SignWheel(core::SignGroup group, unsigned page, std::uint64_t now);
// He chose the sign of this slot. The game's next update looks at the list again, and puts it down only if it still may be.
void PutSign(unsigned slot, std::uint64_t now);
// "sign list" asks the game for its list and says what is in it, by number and kind. "sign put N" is a choice in the wheel. "sign status"
// says what came of it, and what the game says to the player's flags. On any thread.
bool SignCommand(const char* request, char* answer, std::size_t size);

}  // namespace ds2
