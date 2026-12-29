// The place that a piece of an order goes to, as the game's own cargo menu names it, and where in the world that is. The game's own
// functions are called for it, on its own thread only: they know the kinds of orders, and take the locks that their tables need.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

// The delivery place of a piece, or zero: a piece of no order, a spoiled one, or an order without one.
using PlaceOfPiece = std::uintptr_t(std::uintptr_t piece);
inline constexpr Signature kPlaceOfPiece{"Delivery place of a piece",
    "40 53 48 83 EC 40 48 8B D9 48 85 C9 0F 84 ?? ?? ?? ?? C5 F8 57 C0 C5 F8 2F 81 88 00 00 00 0F 83 ?? ?? ?? ?? 8B 81 E8 00 00 00 C1 E8 05"};
// The text that names a delivery place now. A few change their name with the story.
using WordsOfPlace = std::uintptr_t(std::uintptr_t place);
inline constexpr Signature kWordsOfPlace{"Words of a delivery place",
    "40 57 48 83 EC 20 48 8B B9 98 00 00 00 48 85 FF 74 ?? 48 89 5C 24 30 33 DB 48 89 74 24 38 8B 77 20"};
// The structure with this number, or zero. It asks the global itself and never looks at the first word.
using StructureByNumber = std::uintptr_t(std::uintptr_t unused, std::int32_t number);
inline constexpr Signature kStructureByNumber{"Structure by its number", "89 54 24 10 57 48 83 EC 20 48 8B 3D ?? ?? ?? ?? 83 FA FF 75 ?? 33 C0"};

struct PieceGoalCalls {
    PlaceOfPiece* place = nullptr;
    WordsOfPlace* words = nullptr;
    StructureByNumber* structure = nullptr;
    std::uintptr_t structures = 0;  // where the global of all structures is, for the call would fail without one
};
// Each may be null, as where the running game has none. Nothing with any of them missing.
std::optional<PieceGoalCalls> ResolvePieceGoal(const void* place, const void* words, const void* structure) noexcept;

struct PieceGoal {
    std::array<char, 64> name{};               // UTF-8 with a zero at its end, empty when it could not be read
    std::optional<std::array<double, 3>> at;   // in the world
};
// Of this piece, for as long as it is this one. Nothing for a piece that the game's own menu names no place for.
std::optional<PieceGoal> ReadPieceGoal(std::uintptr_t piece, std::uint64_t id, const PieceGoalCalls& calls, std::uintptr_t text_table) noexcept;

}  // namespace decima
