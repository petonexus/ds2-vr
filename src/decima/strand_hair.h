// Hair of single strands. The game draws it beside the parts of a model, so leaving out a head's parts leaves the hair where it is.
// Read in the executable of DS2 1.10.89.0 and not yet seen in the running game.
#pragma once

#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

// Once per frame for each head of hair. Just before it the game notes, by the rule for the whole body, whether this one is drawn.
using UpdateStrandHair = bool(void* hair, const void*, const void*, const void*, const void*, const void*, const void*, const void*);
inline constexpr Signature kUpdateStrandHair{
    "Strand hair update", "40 53 56 57 41 54 41 55 41 57 48 81 EC 88 02 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48"};

// The table of what holds the hair of a body. `site` is the place of kUpdateStrandHair.
std::optional<std::uintptr_t> StrandHairTable(const void* site) noexcept;
// Within that update: this frame does not draw the hair, as the game itself does with a hidden body. False, and nothing is changed, for hair
// that is not the player's, which hangs from him or from a piece of him.
bool LeaveOutStrandHair(void* hair, const void* player, std::uintptr_t table) noexcept;

}  // namespace decima
