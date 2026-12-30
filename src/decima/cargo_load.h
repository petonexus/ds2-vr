#pragma once

#include <cstdint>
#include <optional>

namespace decima {

struct CargoLoadTables {
    std::uintptr_t parameters, controller, manager_slot, manager, profile;
};

struct CargoLoad {
    std::optional<float> weight, capacity;
    std::optional<float> warning_at{};
};

std::optional<CargoLoadTables> ResolveCargoLoadTables() noexcept;
// The on-foot player's published weight and the two adjusted limits of that player's native HUD.
CargoLoad ReadCargoLoad(std::uintptr_t player, const CargoLoadTables& tables) noexcept;

}  // namespace decima
