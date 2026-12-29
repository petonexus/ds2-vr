#include "decima/player_run.h"

#include <windows.h>

#include "decima/memory.h"

namespace decima {

std::optional<core::RunWord> ReadPlayerRun(std::uintptr_t player) noexcept {
    return ReadPlayerRun(player, reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x3245590);
}

std::optional<core::RunWord> ReadPlayerRun(std::uintptr_t player, std::uintptr_t parameters_table) noexcept {
    constexpr std::int32_t kRun = 3, kCrouch = 1;
    std::uintptr_t parameters = 0, controller = 0, table = 0, back = 0;
    std::int32_t level = 0, stance = 0;
    if (!player || !ReadMemory(player + 0x56C8, parameters) || !parameters || !ReadMemory(parameters, table) ||
        table != parameters_table || !ReadMemory(player + 0x5658, controller) || !controller ||
        !ReadMemory(parameters + 0x2B0, back) || back != controller || !ReadMemory(parameters + 0x34C, level)) return {};
    // As 0xE44120, which the end of a run asks (0xFB0080). Whatever cannot be read here is no boost.
    std::uintptr_t boost = 0, state = 0;
    std::uint8_t worn = 0, ready = 0, off = 1;
    float wait = 1;
    const bool boosts = ReadMemory(parameters + 0x9AC, worn) && worn && ReadMemory(parameters + 0x6BE0, ready) && ready &&
                        ReadMemory(parameters + 0x1340, state) && state && ReadMemory(state + 0x70, off) && !off &&
                        ReadMemory(parameters + 0x1338, boost) && boost && ReadMemory(boost + 4, wait) && wait <= 0;
    const bool crouched = ReadMemory(parameters + 0x37C, stance) && stance == kCrouch;
    return core::RunWord{level == kRun, boosts, crouched};
}

}  // namespace decima
