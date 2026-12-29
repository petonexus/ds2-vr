// Puts the pieces on his back in the game's own order, for the last line of the cargo list and for a short shove from below
// (issue 158). What hangs on his arms and his waist stays. `set cargo.settle 0` turns it off.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "core/cargo_facts.h"

namespace live { struct Host; }

namespace ds2 {

void StartLoadSettle(const live::Host& host);
// The switch is on, the game's function is there, and no piece ever went missing with it in this run.
bool MaySettleLoad();
// Wants it once, for this player. The game's thread does it as soon as his hands are free for cargo, within half a second or never.
void AskToSettleLoad(std::uint64_t now, std::uintptr_t player);
// What became of the last wish, once: Settled, InOrder or NotSettled.
std::optional<core::CargoNote> TakeLoadSettled();

// On the game's thread, at the try of the right hand's pick-up part.
void SettleLoad(const void* plugin, std::uint64_t now);
// For a trial, without the list: false when the hands take no cargo now, or the switch is off.
bool SettleLoadForTrial();
std::string LoadSettleReportLocked();  // under the lock of the cargo hands, as JSON

}  // namespace ds2
