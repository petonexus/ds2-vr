#include "decima/cargo_load.h"

#include <windows.h>

#include <cmath>

#include "decima/hand_state.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr std::size_t kParameters = 0x56C8, kController = 0x5658, kAction = 0x7548;
constexpr std::size_t kOwner = 0x2C0, kLoad = 0x1340, kWorking = 0, kPublished = 0xC0;
constexpr std::size_t kProfileList = 0x38, kOrdinal = 0x70, kAllowance = 0x460;

template <typename Value>
bool Read(Address address, std::size_t offset, Value& value) noexcept {
    return address && address <= UINTPTR_MAX - offset && ReadMemory(address + offset, value);
}

Address Pointer(Address address, std::size_t offset = 0) noexcept {
    Address result{};
    return Read(address, offset, result) ? result : 0;
}

struct LoadFields {
    float warning_at, capacity, effective_weight, total_weight;
};

struct Profiles {
    std::int32_t count;
    std::uint32_t reserved;
    Address data;
};

std::optional<float> Allowance(const CargoLoadTables& tables) noexcept {
    const auto manager = Pointer(tables.manager_slot);
    Profiles list{};
    if (!tables.manager || !tables.profile || Pointer(manager) != tables.manager ||
        !Read(manager, kProfileList, list) || list.count < 0 || list.count > 64) return {};
    // Use the same first ordinal-zero entry that the native player weight HUD selects.
    for (int i = 0; i < list.count; ++i) {
        const auto offset = i * sizeof(Address);
        const auto player = Pointer(list.data, offset);
        std::int32_t ordinal{};
        if (!Read(player, kOrdinal, ordinal)) return {};
        if (ordinal != 0) continue;
        float allowance{};
        Profiles again{};
        if (Pointer(player) != tables.profile || !Read(player, kAllowance, allowance) || !std::isfinite(allowance) ||
            !Read(manager, kProfileList, again) || again.count != list.count || again.data != list.data ||
            Pointer(list.data, offset) != player || Pointer(tables.manager_slot) != manager) return {};
        return allowance;
    }
    return {};
}

}  // namespace

std::optional<CargoLoadTables> ResolveCargoLoadTables() noexcept {
    const auto hands = ResolveHandTables();
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    if (!hands || !base) return {};
    return CargoLoadTables{hands->parameters, hands->controller, base + 0x623DF40, base + 0x318A938, base + 0x3191B68};
}

CargoLoad ReadCargoLoad(std::uintptr_t player, const CargoLoadTables& tables) noexcept {
    const auto params = Pointer(player, kParameters), controller = Pointer(player, kController);
    std::int32_t action{};
    if (!tables.parameters || !tables.controller || Pointer(params) != tables.parameters ||
        Pointer(controller) != tables.controller || Pointer(params, kOwner) != player ||
        !Read(controller, kAction, action) || (action != 1 && action != 8)) return {};
    const auto load = Pointer(params, kLoad);
    LoadFields published{}, working{}, latest{};
    if (!Read(load, kPublished, published) || !Read(load, kWorking, working)) return {};
    const auto allowance = Allowance(tables);
    std::int32_t final_action{};
    if (!Read(load, kPublished, latest) || !Read(controller, kAction, final_action) || final_action != action ||
        Pointer(params, kLoad) != load || Pointer(params, kOwner) != player ||
        Pointer(player, kParameters) != params || Pointer(player, kController) != controller) return {};

    CargoLoad result;
    if (std::isfinite(published.total_weight) && published.total_weight >= 0 &&
        published.total_weight == working.total_weight && published.total_weight == latest.total_weight)
        result.weight = published.total_weight;
    if (allowance && published.capacity > 0 && published.capacity == working.capacity && published.capacity == latest.capacity) {
        const auto capacity = published.capacity + *allowance;
        if (std::isfinite(capacity) && capacity > 0) result.capacity = capacity;
        // The player HUD adds the same profile allowance to both bounds.
        // A negative adjusted lower bound disables only the first warning.
        if (result.capacity && published.warning_at == working.warning_at && published.warning_at == latest.warning_at) {
            const auto warning = published.warning_at + *allowance;
            if (std::isfinite(warning)) result.warning_at = warning;
        }
    }
    return result;
}

}  // namespace decima
