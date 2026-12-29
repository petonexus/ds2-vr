// The guns mounted on the truck or motorcycle that the local player drives. Read only.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "decima/ride_battery.h"

namespace decima {

struct RideWeapon {
    std::uint32_t kind = 0;   // 4 waits for a line of sight, 6 throws a cord
    std::uint32_t state = 0;  // 0 stowed, 1 looks for somebody, 2 fires at them; 3 and 4 of the cord
    std::uint32_t due = 0;    // rounds that the gun has been told to fire and has not yet
    bool aimed = false;       // told to fire at a point, with nobody in sight
    std::uint16_t model = 0;  // EDSWeaponId
    std::optional<std::uint32_t> loaded;
    bool operator==(const RideWeapon&) const = default;
};

// Left and right. Nothing without a ride that is certain, and a side without a gun is empty.
std::optional<std::array<std::optional<RideWeapon>, 2>> ReadRideWeapons(const DrivenSample& local, const PeoplesMovers& movers) noexcept;

}  // namespace decima
