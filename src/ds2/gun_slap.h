// A gun that he holds as cargo is drawn by a slap of the other hand on it (issue 148): it goes onto his back by the game's own stow,
// and as soon as it is there the game's own selection draws it, as a choice in the wheel does. `set idea.slap 0` turns it off.
// To take it out: this file and its source, its four lines in hand_cargo and gun_aim, Hand::slapped and GunSelector::Draw.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "decima/gun_select.h"
#include "ds2/hand_cargo.h"

namespace ds2 {

// Under the lock of the cargo hands, once for each update of theirs.
void FeelGunSlapLocked(std::uint64_t now, const HandsNow& hands);
// Whether the hand is to put its piece on the back now, though it has not opened.
bool SlapStowsLocked(std::size_t side);
// On the game's thread after that, with the selector of the guns. `may` is that the hands choose guns now. True when it chose one.
bool DrawSlappedGun(std::uint64_t now, const HandsNow& hands, decima::GunSelector& selector, const decima::GunTables& tables, bool may);
std::string GunSlapReportLocked();  // as JSON

}  // namespace ds2
