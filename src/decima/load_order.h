// The game's own order of the pieces on his back, and all that he carries, to tell that nothing else changed (issue 158).
//
// "Arrange cargo" of the game's menu does three things. It merges what is in material containers and deletes the empty ones, it
// shares the wear among tools of a kind, and it fills arms and waist again by weight. The last step sorts the back alone, and
// only that one keeps every piece and leaves what he hung on himself. It is this function.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "decima/hand_cargo.h"
#include "decima/hand_state.h"
#include "decima/signatures.h"

namespace decima {

// The large and the heavy down, one column. With `only_ask` it says whether the order would change and changes nothing. Without, it
// empties the slot and puts the same pieces back, under the game's own locks. False when they are in order already. `again` is
// the game's own mark of its second round, always false from outside. On the game's thread.
using SortSlot = bool(std::uintptr_t slot, bool only_ask, bool again);
inline constexpr Signature kSortSlot{"Sort the pieces of a slot", "40 55 41 55 48 8D AC 24 78 E0 FE FF B8 88 20 01 00 E8"};

struct CarriedLoad {
    SlotPieces back;
    std::array<SlotPieces, 6> others;  // both arms, both sides of the waist, both hands
    // Every piece is where it was: on the back in any order, elsewhere in the same one.
    bool SamePieces(const CarriedLoad& before) const noexcept;
};
// Nothing when one slot cannot be read whole. A slot that he does not have is an empty one.
std::optional<CarriedLoad> ReadCarriedLoad(std::uintptr_t player, const HandTables& tables) noexcept;

}  // namespace decima
