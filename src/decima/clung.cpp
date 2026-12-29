#include "decima/clung.h"

#include <windows.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr std::size_t kParameters = 0x56C8;  // of the player's entity, as in balance.cpp
constexpr Address kParametersTable = 0x3245590;
constexpr std::size_t kHunters = 0x1338;  // of the parameters: a pointer to what the hunters do to him, 0x50 bytes
// Written anew in each frame by 0x1060FB0: whether there are any, whether they hold him, and how strongly.
constexpr std::size_t kThere = 0, kHold = 1, kStrength = 4;

Address Parameters(Address player, Address module) noexcept {
    Address parameters = 0, table = 0;
    return player && module && ReadMemory(player + kParameters, parameters) && ReadMemory(parameters, table) &&
           table == module + kParametersTable ? parameters : 0;
}

}  // namespace

bool Clung(const void* player_entity) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto parameters = Parameters(reinterpret_cast<Address>(player_entity), base);
    Address hunters = 0;
    std::array<std::byte, 8> now{};
    if (!parameters || !ReadMemory(parameters + kHunters, hunters) ||
        !hunters || !ReadMemory(hunters, now)) return false;
    float strength = 0;
    std::memcpy(&strength, now.data() + kStrength, sizeof strength);
    return now[kThere] <= std::byte{1} && now[kHold] == std::byte{1} && std::isfinite(strength) && strength > 0;
}

bool ShakeOffHeld(const void* player_entity, const void* plugin, Address module, const void* creatures) noexcept {
    const auto player = reinterpret_cast<Address>(player_entity), action = reinterpret_cast<Address>(plugin);
    const auto system = reinterpret_cast<Address>(creatures);
    constexpr Address kFighting = 0x323E4D0, kShakeOff = 0x3263798;
    constexpr std::size_t kController = 0x5658, kActionController = 0x28, kActionParameters = 0x38, kShakeState = 0x25C8;
    constexpr std::size_t kStatePlayer = 0x98, kStateController = 0xA0, kStateParameters = 0xA8, kStateAction = 0x190;
    constexpr std::size_t kAttached = 0x338;
    Address table = 0, controller = 0, own = 0, attached = 0;
    if (!action || !system || !ReadMemory(system + kAttached, attached) || !attached) return false;
    const auto parameters = Parameters(player, module);
    if (!parameters || !ReadMemory(action, table) || table != module + kFighting ||
        !ReadMemory(player + kController, controller) || !controller || !ReadMemory(action + kActionController, own) || own != controller ||
        !ReadMemory(action + kActionParameters, own) || own != parameters) return false;
    const auto state = action + kShakeState;  // the state passed to slot 4 from the try-start at 0xFE0A8D
    return ReadMemory(state, table) && table == module + kShakeOff &&
           ReadMemory(state + kStatePlayer, own) && own == player && ReadMemory(state + kStateController, own) && own == controller &&
           ReadMemory(state + kStateParameters, own) && own == parameters && ReadMemory(state + kStateAction, own) && own == action;
}

bool ShakeOffHeld(const void* player_entity, const void* plugin) noexcept {
    const auto module = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    Address creatures = 0;
    return module && ReadMemory(module + 0x623EA28, creatures) &&
           ShakeOffHeld(player_entity, plugin, module, reinterpret_cast<const void*>(creatures));
}

bool EscapeMove(std::uint8_t requested, bool hunters, bool creature) noexcept {
    return (hunters && requested == 4) || (creature && requested == 0x13);
}

}  // namespace decima
