// Read-only gauges of one on-foot player. Raw values are in the game's own units.
#pragma once

#include <cstdint>
#include <optional>

#include "core/vitals.h"

namespace decima {

struct Gauge {
    float value, maximum;
};

struct LifeGauges {
    std::optional<Gauge> blood, stamina, breath;
    std::optional<float> stamina_ceiling;
    core::StaminaState condition = core::StaminaState::Unknown;
    core::Vitals Levels() const;
};

struct VitalTables {
    std::uintptr_t parameters, controller, life;
    std::uintptr_t hud_slot = 0, aim_controller = 0, aim_info = 0;
};

std::optional<VitalTables> ResolveVitalTables() noexcept;
std::optional<LifeGauges> ReadVitals(std::uintptr_t player, const VitalTables& tables) noexcept;

}  // namespace decima
