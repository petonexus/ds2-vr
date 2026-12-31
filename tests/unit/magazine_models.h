// Models with a removable magazine in the player weapon survey. These are inputs for
// simulated hands and joints. The live game must still supply a valid pair of parts.
#pragma once

#include <cstdint>

namespace magazine_models {

inline constexpr std::uint16_t ids[]{
    10, 11, 12, 13, 14, 15, 16,        // rifles
    17, 18, 19, 20, 22, 23,
    145, 146, 151, 152, 153, 154, 224,
    24, 26, 27,                        // scoped rifles
    28, 29, 30, 31, 32, 33,            // shotguns
    34, 35, 147, 148, 155, 156, 225,
    39, 40, 41, 42,                    // pistols
    44, 45, 46, 47, 48, 49, 157, 158,  // light machine guns
};

constexpr bool Pistol(std::uint16_t id) { return id >= 39 && id <= 42; }
constexpr bool Scoped(std::uint16_t id) { return id == 24 || id == 26 || id == 27; }
constexpr bool Rear(std::uint16_t id) { return (id >= 28 && id <= 35) || id == 147 || id == 148 || id == 155 || id == 156 || id == 225; }

// Main and secondary behaviours share one weapon entity on these models.
inline constexpr std::uint16_t dual_mode[]{
    11, 12, 13, 16, 18, 20, 23,
    30, 33, 35, 146, 148, 152, 153, 154, 156,
};

}  // namespace magazine_models
