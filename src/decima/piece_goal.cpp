#include "decima/piece_goal.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "decima/hand_cargo.h"
#include "decima/memory.h"
#include "decima/piece_facts.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

// READ in the file. Of a piece its kind, and of the kind whose it is: with this one 0x147F2C0 writes a general word and no place.
constexpr std::size_t kKind = 0x38, kWhose = 0x48;
constexpr std::uint8_t kDiscarded = 2;
// Of a delivery place: its locator, whose number goes before its own one (0x1AF3CEF, 0xFF80FB, 0x11D4B96).
constexpr std::size_t kLocator = 0x38, kOwnNumber = 0x48, kLocatorNumber = 0xC0;
constexpr std::int32_t kNoNumber = -1;
// Of a structure: three doubles (0x13F4AB2, 0x1324DEA). The place's own +0x58 is one too, but nobody in the file reads it.
constexpr std::size_t kAt = 0x10;
// Of the function that finds a structure: its load of the global.
constexpr std::size_t kLoad = 9, kLoadTo = 12, kAfterLoad = 16;

std::optional<std::array<double, 3>> WhereIs(Address place, const PieceGoalCalls& calls) noexcept {
    constexpr double kFarthest = 1e6;
    Address locator = 0, all = 0;
    std::int32_t number = kNoNumber;
    if (!ReadMemory(place + kLocator, locator) || !ReadMemory(locator ? locator + kLocatorNumber : place + kOwnNumber, number) ||
        number == kNoNumber || !ReadMemory(calls.structures, all) || !all) return {};
    const auto structure = calls.structure(0, number);
    std::array<double, 3> at{};
    if (!structure || !ReadMemory(structure + kAt, at) || std::ranges::all_of(at, [](double v) { return v == 0; }) ||
        !std::ranges::all_of(at, [](double v) { return std::abs(v) < kFarthest; })) return {};
    return at;
}

}  // namespace

std::optional<PieceGoalCalls> ResolvePieceGoal(const void* place, const void* words, const void* structure) noexcept {
    const auto code = reinterpret_cast<Address>(structure);
    std::array<std::uint8_t, 3> load{};
    std::int32_t to = 0;
    if (!place || !words || !code || !ReadMemory(code + kLoad, load) || load != std::array<std::uint8_t, 3>{0x48, 0x8B, 0x3D} ||
        !ReadMemory(code + kLoadTo, to)) return {};
    return PieceGoalCalls{reinterpret_cast<PlaceOfPiece*>(reinterpret_cast<Address>(place)), reinterpret_cast<WordsOfPlace*>(reinterpret_cast<Address>(words)),
                          reinterpret_cast<StructureByNumber*>(code), code + kAfterLoad + to};
}

std::optional<PieceGoal> ReadPieceGoal(std::uintptr_t piece, std::uint64_t id, const PieceGoalCalls& calls, std::uintptr_t text_table) noexcept {
    Address kind = 0;
    std::uint8_t whose = kDiscarded;
    if (id == kNoPiece || PieceId(piece) != id || !ReadMemory(piece + kKind, kind) || !kind || !ReadMemory(kind + kWhose, whose) ||
        whose == kDiscarded) return {};
    const auto place = calls.place(piece);
    if (!place) return {};
    PieceGoal goal;
    ReadText(calls.words(place), text_table, goal.name);
    goal.at = WhereIs(place, calls);
    return goal.name.front() || goal.at ? std::optional(goal) : std::nullopt;
}

}  // namespace decima
