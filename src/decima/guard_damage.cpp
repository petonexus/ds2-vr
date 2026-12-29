#include "decima/guard_damage.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "decima/memory.h"

namespace decima {

bool GuardDamageSites(const void* reducer, const void* classifier) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<std::uintptr_t>(reducer) == base + 0xF82610 &&
           reinterpret_cast<std::uintptr_t>(classifier) == base + 0xF82E30;
}

bool GuardContextOwns(const void* context, const void* player) noexcept {
    std::uintptr_t owner = 0;
    return context && player && ReadMemory(reinterpret_cast<std::uintptr_t>(context), owner) &&
           owner == reinterpret_cast<std::uintptr_t>(player);
}

std::optional<AttackDamage> ReadAttackDamage(const void* attack) noexcept {
    const auto at = reinterpret_cast<std::uintptr_t>(attack);
    AttackDamage current{};
    if (!at || !ReadMemory(at, current.kind) || !ReadMemory(at + 0x20, current.channels) ||
        !std::ranges::all_of(current.channels, [](float f) { return std::isfinite(f); })) return {};
    return current;
}

std::optional<std::array<bool, 2>> ReadGuardClassification(const void* context) noexcept {
    std::array<std::uint8_t, 2> sides{};
    if (!context || !ReadMemory(reinterpret_cast<std::uintptr_t>(context) + 0x14, sides) || sides[0] > 1 || sides[1] > 1)
        return {};
    return std::array{sides[1] != 0, sides[0] != 0};  // left, right
}

bool CloseBlow(std::uint16_t kind) noexcept {
    // From the game's own list of attacks (EDSAttackId), first and last of each run. Only 421, 475 and 480 were ever recorded
    // on a guard. Left out on purpose: what is shot, thrown or explodes, fire, gas, vehicles, falls, and creatures of another size.
    constexpr std::array<std::array<std::uint16_t, 2>, 14> kBlows{{
        {364, 372}, {382, 390}, {401, 410}, {412, 412},              // rods, and one blade
        {417, 417}, {421, 422}, {426, 451}, {475, 480}, {501, 506},  // pushes, kicks, punches, rods and blades
        {526, 528}, {578, 582}, {599, 599}, {771, 779}, {786, 811},  // knives, kicks, pushes and blades
    }};
    return std::ranges::any_of(kBlows, [&](const auto& run) { return kind >= run[0] && kind <= run[1]; });
}

std::string DescribeHit(const AttackDamage& before, const AttackDamage& after, const std::optional<std::array<bool, 2>>& sides) {
    char text[224];
    const auto& [a, b, c, d] = before.channels;
    const auto& [e, f, g, h] = after.channels;
    std::snprintf(text, sizeof text, "a hit of kind %u with %s: %.4g %.4g %.4g %.4g became %.4g %.4g %.4g %.4g", before.kind,
                  !sides ? "no guard asked for" : (*sides)[0] ? (*sides)[1] ? "both arms up" : "the left arm up" :
                  (*sides)[1] ? "the right arm up" : "no guard", a, b, c, d, e, f, g, h);
    return text;
}

}  // namespace decima
