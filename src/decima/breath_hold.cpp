#include "decima/breath_hold.h"

#include <windows.h>

#include <array>

#include "decima/memory.h"

namespace decima {

namespace {

std::uintptr_t ParametersTable() noexcept { return reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x3245590; }

}  // namespace

bool BreathHoldOpen(std::uintptr_t player) noexcept { return BreathHoldOpen(player, ParametersTable()); }
bool BreathHeld(std::uintptr_t player) noexcept { return BreathHeld(player, ParametersTable()); }

// STOP_BREATH_LEFT_ACTIVE and STOP_BREATH_RIGHT_ACTIVE, which 0x10DEB00 raises while the breath is really held.
bool BreathHeld(std::uintptr_t player, std::uintptr_t parameters_table) noexcept {
    constexpr std::uint32_t kActive = 1u << (157 % 32) | 1u << (158 % 32);
    std::uintptr_t parameters = 0, table = 0;
    std::uint32_t flags = 0;
    return player && ReadMemory(player + 0x56C8, parameters) && parameters && ReadMemory(parameters, table) &&
           table == parameters_table && ReadMemory(parameters + 0x5D0 + 157 / 32 * 4, flags) && (flags & kActive);
}

// As the guard's plugin asks before it starts to hold the breath (0x102A530).
bool BreathHoldOpen(std::uintptr_t player, std::uintptr_t parameters_table) noexcept {
    std::uintptr_t parameters = 0, controller = 0, table = 0, back = 0;
    std::array<std::uint32_t, 9> flags{};           // EDSPlayerActionFlagExported
    std::array<std::uint64_t, 2> plugins{};         // locks of the action plugins
    std::uint32_t buttons = 0;                      // locks of the input functions 192 to 223
    if (!player || !ReadMemory(player + 0x56C8, parameters) || !parameters || !ReadMemory(parameters, table) ||
        table != parameters_table || !ReadMemory(player + 0x5658, controller) || !controller ||
        !ReadMemory(parameters + 0x2B0, back) || back != controller || !ReadMemory(parameters + 0x5D0, flags) ||
        !ReadMemory(controller + 0x7388, plugins) || !ReadMemory(controller + 0x7310, buttons)) return false;
    const auto flag = [&](unsigned number) { return flags[number / 32] >> (number % 32) & 1; };
    constexpr unsigned kEnabled = 280, kWithWeapon = 48, kAiming = 101, kReloading = 109, kBreathStop = 195;
    constexpr std::uint64_t kGuard = 1ull << 40 | 1ull << 19;
    return flag(kEnabled) && !flag(kWithWeapon) && !flag(kAiming) && !flag(kReloading) && !((plugins[0] | plugins[1]) & kGuard) &&
           !(buttons >> (kBreathStop % 32) & 1);
}

}  // namespace decima
