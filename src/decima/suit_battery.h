// The player's own battery, and the colour that the game gives the lights of the suit and of the gloves for it. Read only.
#pragma once

#include <cstdint>
#include <optional>

#include "core/suit_battery.h"

namespace decima {

struct SuitBatteryTables {
    std::uintptr_t inventory, battery;
};
std::optional<SuitBatteryTables> ResolveSuitBatteryTables() noexcept;

struct SuitCharge {
    float level, maximum;
    core::SuitBattery::Light light;
    core::SuitBattery Gauge() const { return {core::BatteryPercent(level, maximum), light}; }
};
std::optional<SuitCharge> ReadSuitCharge(std::uintptr_t player, const SuitBatteryTables& tables) noexcept;

}  // namespace decima
