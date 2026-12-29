#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "decima/signatures.h"

namespace decima {

using GuardDamage = void(void* context, void* attack);
inline constexpr Signature kGuardReducer{
    "Player guard damage reduction",
    "48 89 5C 24 18 48 89 7C 24 20 41 56 48 83 EC 20 4C 8B F2 48 8B D9 E8 ?? ?? ?? ?? 33 FF 84 C0 75 3B"};
// The first call tells it from the function at 0xF83CB0, which starts with the same bytes up to there.
inline constexpr Signature kGuardClassifier{
    "Player incoming attack guard classification",
    "48 89 5C 24 08 48 89 74 24 10 57 48 81 EC C0 00 00 00 33 FF 48 8B F2 48 89 79 0C 48 8B D9 66 89 79 14 "
    "E8 99 03 00 00 84 C0"};

struct AttackDamage {
    std::uint16_t kind;
    std::array<float, 4> channels;
};

bool GuardDamageSites(const void* reducer, const void* classifier) noexcept;
bool GuardContextOwns(const void* context, const void* player) noexcept;
std::optional<AttackDamage> ReadAttackDamage(const void* attack) noexcept;
std::optional<std::array<bool, 2>> ReadGuardClassification(const void* context) noexcept;
// Whether an attack of this kind is a blow of somebody within reach: a hand, a foot, a rod or a blade. A kind that is not on the
// list is none: a guard that says nothing is better than one that buzzes for every bullet.
bool CloseBlow(std::uint16_t kind) noexcept;
// One line for the log. `sides`: the left and the right arm counted as a guard, or the game did not ask.
std::string DescribeHit(const AttackDamage& before, const AttackDamage& after, const std::optional<std::array<bool, 2>>& sides);

}  // namespace decima
