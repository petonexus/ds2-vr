// The most that the game may keep of its textures on the card. DS2 1.10.89.0. See the hook map row "Render data caps, set".
//
// The game keeps textures until they fill a cap that comes from the texture quality alone: 6000 MB at Very High, 3400 at High. The cap
// is not the quality: how fine a texture may be stays as the player chose, and only what is kept beyond the wanted ones goes.
#pragma once

#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima::store {

// At the match `mov rbp, [rip + displacement]` loads the render device, and the budgets lie at a fixed place in it.
inline constexpr Signature kCapsSet{
    "Render data caps, set",
    "48 8B 2D ?? ?? ?? ?? 48 81 C5 88 A4 0E 00 48 8D 5D 70 48 8B CB FF 15 ?? ?? ?? ?? 48 85 FF 75 0E 48 85 F6 75 09 40 88 B5 D8 08 00 00"};

inline constexpr std::uint64_t kMegabyte = 1ull << 20;
inline constexpr std::uint64_t kVeryHigh = 6000 * kMegabyte;  // the game's own cap at Very High, the only one the mod lowers

// The place of the pointer to the render device, from the code at the match.
std::optional<std::uintptr_t> DeviceOf(const void* caps_set) noexcept;

struct Store {
    std::uint64_t most, kept;  // bytes: the cap as it is now, and what the game keeps under it
};
// Nothing while the game has no device, uses no caps, or holds numbers that are none of its own and not `ours`: then the place is not
// what it was taken for.
std::optional<Store> Read(std::uintptr_t device, std::uint64_t ours) noexcept;

// `ours` while `lower`, the game's own at Very High otherwise. A cap of a lower quality is never touched, and `ours` may be none of the
// game's own numbers: nobody could tell whose it is. The cap it leaves, or nothing.
std::optional<std::uint64_t> Hold(std::uintptr_t device, std::uint64_t ours, bool lower) noexcept;

}  // namespace decima::store
