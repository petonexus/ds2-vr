// What is seen and heard of a gun that is loaded by hand: the slide of its own model and two of its own sounds. The game's reload
// keeps its sounds in the animation of the body, which a reload by hand does not play.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

using PlayWeaponSound = void(void* weapon, const void* sound, const void* joint);
using PulseModelVariable = void(void* model, int variable, const float* value, float seconds);

inline constexpr Signature kPlayWeaponSound{
    "Sound of a weapon", "48 85 D2 0F 84 ?? ?? ?? ?? 53 56 57 48 81 EC B0 00 00 00 48 8B 05"};
// The reload state pulls the slide here. The function it calls has too common a shape to be found by its own bytes.
inline constexpr Signature kSlideCall{
    "Slide of a weapon, call", "E8 ?? ?? ?? ?? 89 AF 74 03 00 00 44 89 B7 78 03 00 00 E9 C7 FD FF FF"};

inline constexpr std::array<std::uint8_t, 14> kPulseStart{  // how that function begins
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x63, 0xDA, 0x48};

struct BoltCalls {
    PlayWeaponSound* sound;
    PulseModelVariable* pulse;
};
std::optional<BoltCalls> ResolveBoltCalls(void* (*find)(void*, const Signature&), void* context) noexcept;

// In the weapon's own update, as the calls of gun_magazine.h.
void ClickEmpty(std::uintptr_t weapon, const BoltCalls& calls);  // the gun's own sound of a trigger that fires nothing
void SlideBolt(std::uintptr_t weapon, const BoltCalls& calls);

}  // namespace decima
