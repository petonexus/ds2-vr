#pragma once

#include "decima/arm_pose.h"
#include "decima/gun_aim.h"

namespace decima {

// Slot 49 returns the caller's WorldTransform buffer after resolving its current barrel helper.
using MuzzleTransform = void*(void* behaviour, void* output);
inline constexpr Signature kMuzzleTransform{
    "Weapon muzzle transform, virtual slot 49",
    "40 53 48 83 EC 20 48 8B 01 48 8B DA 44 8B 81 A4 05 00 00 FF 90 80 01 00 00"};

// The launchers have their own slot 49, which picks the tube of the next round. Same arguments, same answer.
inline constexpr Signature kLauncherMuzzle{
    "Launcher muzzle transform, virtual slot 49", "40 53 48 83 EC 20 4C 8B 49 30 48 8B DA 41 8B 51 38 83 FA 08"};

// Called only on the native return path, while the caller owns the transform.
std::optional<BodyFrame> ReadMuzzle(const void* behaviour, const void* output, Gun expected) noexcept;

}  // namespace decima
