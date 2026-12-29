// The battery of the truck or motorcycle the local player drives, read from the vehicle itself.
#pragma once

#include <cstdint>

#include "decima/near_camera.h"

namespace decima {

enum class BatteryState : std::uint8_t { Off, Tables, Vehicle, Driver, Battery, Value, Changed, Ready };

struct RideBattery {
    BatteryState state = BatteryState::Off;
    bool bike = false, charging = false;
    float level = 0, maximum = 0;
    float extra = 0;  // what a charger may have filled past the maximum
    float dead = 0;   // seconds left without power after it ran out, or zero
    bool operator==(const RideBattery&) const = default;
};

struct BatteryTables {
    std::uintptr_t battery, driver;
};

std::optional<BatteryTables> ResolveBatteryTables() noexcept;
RideBattery ReadRideBattery(const DrivenSample& local, const PeoplesMovers& movers, const BatteryTables& tables) noexcept;

}  // namespace decima
