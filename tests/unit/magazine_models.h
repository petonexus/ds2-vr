// Models with a removable magazine in the player weapon survey. These are inputs for
// simulated hands and joints. The live game must still supply a valid pair of parts.
#pragma once

#include <cstdint>

namespace magazine_models {

inline constexpr std::uint16_t ids[]{
    10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 22, 23, 145, 146, 151, 152, 153, 154, 224,  // rifles
    24, 26, 27,                                                                          // scoped rifles
    28, 29, 30, 31, 32, 33, 34, 35, 147, 148, 155, 156, 225,                              // shotguns
    39, 40, 41, 42,                                                                      // pistols
    44, 45, 46, 47, 48, 49, 157, 158,                                                     // light machine guns
};

constexpr bool Pistol(std::uint16_t id) { return id >= 39 && id <= 42; }

}  // namespace magazine_models
