// The game's own list of signs (issue 184): which ones he has, whether each may be put down where he stands, and the request that puts
// one down. READ in the file, never tried in the game.
//
// The list is filled as the game opens it. Each row has one command, and the manager's update takes the command that is requested: it
// computes the place by itself, in front of the player, and asks neither whether the list is open nor for the camera.
#pragma once

#include <cstdint>
#include <optional>

#include "core/sign_page.h"
#include "decima/hand_state.h"
#include "decima/signatures.h"

namespace decima {

using FillSigns = void(void* manager);
inline constexpr Signature kFillSigns{"Native list of signs, filled",
    "4C 8B DC 49 89 4B 08 57 48 81 EC 00 01 00 00 48 8B 05 ?? ?? ?? ?? 48 8B F9 48 8B 40 50 48 89 44 24 58 48 85 C0"};
// Once per update of the manager, on its thread: takes the first requested command.
using ServeSigns = void(void* manager, float seconds);
inline constexpr Signature kServeSigns{"Native sign request consumer",
    "C5 FA 11 4C 24 10 4C 8B DC 49 89 4B 08 55 41 54 41 56 49 8D 6B 88 48 81 EC 60 01 00 00 48 8B 05 ?? ?? ?? ?? 45 33 E4 4C 8B D1"};

struct SignTables {
    std::uintptr_t manager, lists, interface, text;  // the first three are the places of the game's pointers. No text: no names.
};
// From the function that fills the list, which names the first two.
std::optional<SignTables> ResolveSigns(const void* fill) noexcept;

// Whether this is the manager that the tables name, and its list is not open in the game's own interface, which owns the rows then.
bool SignsAreOurs(const void* manager, const SignTables& tables) noexcept;
// Nothing unless every row is what a sign's row should be.
std::optional<core::SignList> ReadSigns(const SignTables& tables) noexcept;
// Requests the command of that sign's row, when the list as it is now offers it. Then the manager's update puts it down.
bool RequestSign(const SignTables& tables, std::uint8_t type) noexcept;
// Whether the request was taken, as it is at the end of that update.
bool SignRequested(const SignTables& tables, std::uint8_t type) noexcept;
// Every sign in the loaded world, his and those of others.
std::optional<int> SignsInWorld(const SignTables& tables) noexcept;

// What the game asks of the player before it lets the list open (0xE90A40): ENABLE_BUILD_SIGNBOARD, and none of the flags that forbid it.
struct SignLeave {
    bool enabled, refused;
    constexpr explicit operator bool() const { return enabled && !refused; }
};
SignLeave MaySign(const HandState& hands) noexcept;

}  // namespace decima
