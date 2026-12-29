#include "decima/zipline.h"

#include <windows.h>

#include <array>
#include <cstring>

#include "decima/hand_state.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr std::size_t kController = 0x5658, kActions = 0x73A0, kPlugin = 0x70, kAction = 0x7548;
constexpr std::size_t kModuleController = 0x28, kOwner = 0x30, kState = 0x118, kSource = 0x150;
constexpr std::size_t kTarget = 0x158, kCount = 0x160, kEntries = 0x168, kGate = 0x290;
using Snapshot = std::array<std::byte, kGate + 1>;

struct Candidate {
    std::uint64_t id;
    std::byte remaining[0x28];
};
static_assert(sizeof(Candidate) == 0x30);

Address Pointer(Address base, std::size_t offset = 0) {
    Address result{};
    return base && base <= UINTPTR_MAX - offset && ReadMemory(base + offset, result) ? result : 0;
}

template <class T>
T Field(const Snapshot& sample, std::size_t at) {
    T value{};
    std::memcpy(&value, sample.data() + at, sizeof value);
    return value;
}

bool Named(std::uint64_t id) { return id && id != UINT64_MAX; }

}  // namespace

std::optional<ZiplineTables> ResolveZiplineTables() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto hands = ResolveHandTables();
    const auto plugin = base + 0x323D3D0;
    std::array<Address, 35> slots;
    if (!hands || !ReadMemory(plugin, slots) || slots[1] != base + 0x1031160 || slots[5] != base + 0x1031210 ||
        slots[28] != base + 0x10320A0 || slots[34] != base + 0x1030CE0) return {};
    return ZiplineTables{hands->controller, plugin};
}

std::optional<ZiplineChoice> ReadZipline(std::uintptr_t player, const ZiplineTables& tables) noexcept {
    const auto controller = Pointer(player, kController);
    HandState hands;
    if (!controller || !tables.controller || !tables.plugin || Pointer(controller) != tables.controller ||
        controller > UINTPTR_MAX - kAction || !ReadMemory(controller + kAction, hands.action)) return {};
    if (!OnZipline(hands)) return ZiplineChoice{};
    const auto plugin = Pointer(Pointer(controller, kActions), kPlugin);
    Snapshot data;
    if (!ReadMemory(plugin, data) || Field<Address>(data, 0) != tables.plugin || Field<Address>(data, kModuleController) != controller ||
        Field<Address>(data, kOwner) != player) return {};
    const auto source = Field<std::uint64_t>(data, kSource), target = Field<std::uint64_t>(data, kTarget);
    const auto count = Field<unsigned>(data, kCount);
    const auto entries = Field<Address>(data, kEntries);
    std::array<Candidate, 128> list;  // an observation bound, never a limit on the game's own choices
    if (count > list.size() || (count && !ReadMemory(entries, list.data(), count * sizeof(Candidate)))) return {};
    ZiplineChoice choice{true, Field<std::uint8_t>(data, kState), count, Named(source), Named(target) && source != target};
    choice.gate = (Field<std::uint8_t>(data, kGate) & 8) != 0;
    for (unsigned i = 0; choice.target && i < count; ++i) {
        if (list[i].id != target) continue;
        if (choice.selected) {
            choice.selected = 0;
            break;
        }
        choice.selected = i + 1;
    }
    choice.listed = choice.selected != 0;
    if (choice.listed) choice.target_id = target;
    // Only the fields that define this choice must survive the list read. Animation elsewhere is immaterial.
    Snapshot after;
    if (!ReadMemory(plugin, after) || Field<Address>(after, 0) != tables.plugin || Field<Address>(after, kOwner) != player ||
        Field<Address>(after, kModuleController) != controller || Field<std::uint8_t>(after, kState) != choice.state ||
        Field<Address>(after, kSource) != source || Field<Address>(after, kTarget) != target ||
        Field<unsigned>(after, kCount) != count || Field<Address>(after, kEntries) != entries ||
        (Field<std::uint8_t>(after, kGate) & 8) != (choice.gate ? 8 : 0) || Pointer(player, kController) != controller ||
        Pointer(Pointer(controller, kActions), kPlugin) != plugin || !ReadMemory(controller + kAction, hands.action) || !OnZipline(hands))
        return {};
    return choice;
}

}  // namespace decima
