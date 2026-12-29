// The structures that stand in the world: what the players and the game have built, from the game's own list of them. Read only.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace decima {

struct Structure {
    std::uint8_t category = 0;  // EDSConstructionPointCategory: 4 a watchtower, 5 a catapult, 9 a zipline, 23 a fixed gun, 28 a search light
    std::uint32_t number = 0;
    std::array<double, 3> place{};
    double away = 0;  // metres
};

struct Structures {
    unsigned known = 0;             // all that the list holds, wherever they stand
    unsigned left_out = 0;          // entries that are no structure as we know them
    std::vector<Structure> nearest;
};

// Where the game keeps its list, or zero in another build.
std::uintptr_t ResolveStructures() noexcept;
// The nearest `most` within `metres`. Nothing when the list is not there.
std::optional<Structures> ReadStructures(std::uintptr_t list, const std::array<double, 3>& from, double metres, std::size_t most);

}  // namespace decima
