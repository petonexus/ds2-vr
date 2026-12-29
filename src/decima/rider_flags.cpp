#include "decima/rider_flags.h"

#include <array>
#include <cstddef>
#include <cstdint>

#include "decima/memory.h"

namespace decima {

std::optional<RiderFlags> ReadRiderFlags(const void* player) noexcept {
    constexpr std::size_t kController = 0x5658, kParameters = 0x56C8, kParametersController = 0x2B0, kFlags = 0x5D0;
    // EDSPlayerActionFlagExported. 0xF90580 and 0x1173DB0, the updates of two states of a ride, set and clear the second, one of them
    // by the speed, and 0x100A300 asks it before it looks for a piece.
    constexpr unsigned kSubjectCamera = 2, kCanPickupLowerAction = 75, kHasCoffinBoard = 318;
    std::uintptr_t controller = 0, parameters = 0, back = 0;
    std::array<std::uint32_t, 10> words{};
    const auto at = reinterpret_cast<std::uintptr_t>(player);
    if (!at || !ReadMemory(at + kController, controller) || !controller || !ReadMemory(at + kParameters, parameters) || !parameters ||
        !ReadMemory(parameters + kParametersController, back) || back != controller || !ReadMemory(parameters + kFlags, words)) return {};
    const auto flag = [&](unsigned number) { return (words[number / 32] >> (number % 32) & 1) != 0; };
    return RiderFlags{reinterpret_cast<ActionFlags*>(parameters + kFlags), flag(kSubjectCamera), flag(kCanPickupLowerAction), flag(kHasCoffinBoard)};
}

}  // namespace decima
