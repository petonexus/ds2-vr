#include "decima/ladder_top.h"

#include <windows.h>

#include <cmath>

#include "decima/memory.h"

namespace decima {
namespace {

constexpr std::uintptr_t kSensor = 0x38, kFound = 0x72, kEdgeUp = 0x88, kEdgeOwner = 0xF0;  // of the ledge sensor
constexpr std::uintptr_t kLadder = 0x5F0, kAheadBlocked = 0x434;  // of the plugin

}  // namespace

std::optional<LadderEnd> ReadLadderEnd(const void* object, const void* player) noexcept {
    const auto plugin = reinterpret_cast<std::uintptr_t>(object), actor = reinterpret_cast<std::uintptr_t>(player);
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    std::uintptr_t table = 0, back = 0, sensor = 0;
    std::uint64_t ladder = 0, owner = 0;
    std::uint8_t blocked = 0, found = 0;
    LadderEnd end;
    if (!plugin || !actor || !ReadMemory(plugin, table) || table != base + 0x323EDA8 || !ReadMemory(plugin + 0x30, back) || back != actor ||
        !ReadMemory(plugin + kSensor, sensor) || !sensor || !ReadMemory(plugin + kAheadBlocked, blocked) || !ReadMemory(plugin + kLadder, ladder) ||
        !ReadMemory(sensor + kFound, found) || !ReadMemory(sensor + kEdgeOwner, owner) || !ReadMemory(sensor + kEdgeUp, end.edge_height)) return {};
    end.ahead_blocked = blocked != 0;
    end.edge = found != 0 && owner != ladder && std::isfinite(end.edge_height);
    return end;
}

}  // namespace decima
