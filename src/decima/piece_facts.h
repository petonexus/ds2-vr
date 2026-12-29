// What the game knows of one piece of cargo and its own cargo menu tells of it: the name, the weight, how much is left of the
// case and of the contents, and the care it asks for. Read only, and nothing is called.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/cargo_facts.h"

namespace decima {

// The table of the game's texts, or zero in another build. Without it a piece has no name, and the rest is still read.
std::uintptr_t ResolvePieceText() noexcept;
// The words of one text resource of the game, whole letters only. It stays as it was when this is no plain line of text.
void ReadText(std::uintptr_t resource, std::uintptr_t text_table, std::array<char, 64>& name) noexcept;

// Of this piece, for as long as it is this one: a piece that is another by now, or no piece, gives nothing. A single value that
// is not certain is missing in the answer.
std::optional<core::CargoFacts> ReadPieceFacts(std::uintptr_t piece, std::uint64_t id, std::uintptr_t text_table) noexcept;

}  // namespace decima
