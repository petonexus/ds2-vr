#include "decima/board_boost.h"

#include <windows.h>

#include "decima/memory.h"

namespace decima {

std::optional<core::BoostWord> ReadBoardBoost(const void* state, const void* player) noexcept {
    return ReadBoardBoost(state, player, reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)));
}

std::optional<core::BoostWord> ReadBoardBoost(const void* state, const void* player, std::uintptr_t base) noexcept {
    // The same way from the Drive state to the vehicle as DrivenVehicle goes, for the kind that it leaves out.
    constexpr std::uint32_t kDriving = 14, kBoard = 3, kBoosts = 0x40;
    constexpr std::uintptr_t kDriverTable = 0x325E2A0, kSettings = 0x6281F68;
    const auto at = reinterpret_cast<std::uintptr_t>(state), entity = reinterpret_cast<std::uintptr_t>(player);
    std::uintptr_t controller = 0, owner = 0, plugin = 0, table = 0, vehicle = 0, bound = 0, settings = 0, options = 0;
    std::uint32_t action = 0, kind = 0, flags = 0;
    std::uint8_t toggles = 0;
    if (!base || !at || !entity || !ReadMemory(at + 0xA0, controller) || !controller || !ReadMemory(entity + 0x5658, owner) ||
        controller != owner || !ReadMemory(controller + 0x7548, action) || action != kDriving || !ReadMemory(at + 0x190, plugin) ||
        !plugin) return {};
    const auto driver = plugin + 0x2A8;
    if (!ReadMemory(driver, table) || table != base + kDriverTable || !ReadMemory(driver + 0x30, vehicle) || !vehicle ||
        !ReadMemory(vehicle + 0x490, kind) || kind != kBoard || !ReadMemory(vehicle + 0x5C0, bound) || bound != driver ||
        !ReadMemory(driver + 0x8C, flags)) return {};
    // Without the option a press is taken for a switch, as the game has it at first.
    const bool known = ReadMemory(base + kSettings, settings) && settings && ReadMemory(settings + 0xA0, options) && options &&
                       ReadMemory(options + 0x70, toggles);
    return core::BoostWord{(flags & kBoosts) != 0, !known || toggles == 1};
}

}  // namespace decima
