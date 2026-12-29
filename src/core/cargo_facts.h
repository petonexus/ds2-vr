// What the mod shows of one piece of cargo: on the label beside the box in his hand, and in the list of those that he carries. A
// value that could not be read for certain is missing here, and is drawn as a dash.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace core {

// What the contents ask of whoever carries them, in the order of the game's own list.
enum class CargoCare : std::uint8_t { Normal, Fragile, Delicate, Danger, Timefall, Equipment, LivingThing, KeepLevel, Cool, DangerCool };
inline constexpr unsigned kCargoCares = 10;

struct CargoFacts {
    std::array<char, 64> name{};  // UTF-8 with a zero at its end. Empty when there is none to show
    std::optional<float> kilos;
    std::optional<std::uint8_t> box, contents;  // what is left of the case and of what is in it, in percent
    bool cased = true;  // equipment has no case, and all its wear is that of the contents
    std::optional<CargoCare> care;
    std::string_view Name() const { return {name.data(), static_cast<std::size_t>(std::find(name.begin(), name.end(), '\0') - name.begin())}; }
    std::optional<std::uint8_t> Wear() const { return cased ? box : contents; }  // the one number that says how well it is
    bool operator==(const CargoFacts&) const = default;
};

// Where a piece of an order goes: its name as the game's own cargo menu writes it, and how far it is from him.
struct CargoGoal {
    std::array<char, 64> name{};          // as that of a piece
    std::optional<std::uint32_t> metres;  // as the crow flies, rounded as it is written, so that a step draws nothing anew
    std::string_view Name() const { return {name.data(), static_cast<std::size_t>(std::find(name.begin(), name.end(), '\0') - name.begin())}; }
    bool operator==(const CargoGoal&) const = default;
};

// Whole percent, down: a scratched case never says 100, and one that still holds never says 0. Nothing without a whole to
// measure by, as for a piece that has no contents.
inline std::optional<std::uint8_t> PercentLeft(float life, float whole) {
    if (!(whole > 0 && life >= 0 && life <= whole * 1.001f) || !std::isfinite(whole)) return {};
    const float percent = std::floor(100 * life / whole + .001f);
    return static_cast<std::uint8_t>(std::clamp(percent, life > 0 ? 1.f : 0.f, 100.f));
}

// One row of the list. The number is the game's own for the piece, and no address of the game comes with it.
struct CargoRow {
    std::uint64_t id = ~std::uint64_t{0};
    CargoFacts facts;
    bool fits = false;  // the game would let the right hand have it now
    bool settles = false;  // no piece: the line after them all, which puts the back in the game's order (issue 158)
    bool operator==(const CargoRow&) const = default;
};
// What the list says under its rows in place of what the controls do: the lit piece does not fit his hand, or what became of the
// load after he asked for the game's order.
enum class CargoNote : std::uint8_t { None, NoFit, Settled, InOrder, NotSettled };
// The rows that are on view, out of all that he carries.
struct CargoPage {
    static constexpr unsigned kRows = 7;
    std::array<CargoRow, kRows> rows{};
    unsigned count = 0;  // of `rows`
    unsigned first = 0;  // which piece of all is the first row
    unsigned total = 0;
    bool vehicle = false;  // what lies on the vehicle beside him, not on him
    // The row of this piece of all, or null while it is not among them.
    const CargoRow* Row(unsigned chosen) const {
        return chosen >= first && chosen - first < count && count <= kRows ? &rows[chosen - first] : nullptr;
    }
    bool operator==(const CargoPage&) const = default;
};

}  // namespace core
