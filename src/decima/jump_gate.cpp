#include "decima/jump_gate.h"

#include <windows.h>

#include "decima/memory.h"

namespace decima {
namespace {

template <typename T>
std::optional<T> LocalJumpField(const void* object, const void* actor, std::uintptr_t offset) noexcept {
    const auto plugin = reinterpret_cast<std::uintptr_t>(object), player = reinterpret_cast<std::uintptr_t>(actor);
    if (!plugin || !player) return {};
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    std::uintptr_t table = 0, local = 0, controller = 0;
    T value{};
    if (!base || !ReadMemory(plugin, table) || table != base + 0x323F338 ||
        !ReadMemory(player + 0x5658, local) || !local ||
        !ReadMemory(plugin + 0x28, controller) || controller != local ||
        !ReadMemory(plugin + offset, value)) return {};
    return value;
}

}  // namespace

std::optional<std::uint8_t> LocalJumpRequest(const void* plugin, const void* player) noexcept {
    return LocalJumpField<std::uint8_t>(plugin, player, 0x3F0);
}

std::optional<std::uint16_t> LocalJumpChoice(const void* plugin, const void* player) noexcept {
    return LocalJumpField<std::uint16_t>(plugin, player, 0x11A);
}

}  // namespace decima
