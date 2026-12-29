#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace core {

// The battery of the vehicle the player drives, as the game's map writes it.
struct RideGauge {
    static constexpr std::uint16_t kMissing = 0xFFFF;
    std::uint16_t percent = kMissing;  // a charger can fill it past its maximum, so more than 100 is possible
    bool charging = false;
    bool empty = false;  // ran out, and stands still until some of it is back
    bool Visible() const { return percent != kMissing; }
    bool operator==(const RideGauge&) const = default;
};

// Whole percents, rounded down, and never zero while anything is left. A level that cannot be one gives none.
inline std::uint16_t BatteryPercent(float level, float maximum) {
    if (!std::isfinite(level) || !std::isfinite(maximum) || !(maximum > 0) || !(level >= 0)) return RideGauge::kMissing;
    if (level == 0) return 0;
    const float percent = std::floor(level / maximum * 100);
    return percent < 1000 ? static_cast<std::uint16_t>(std::max(percent, 1.f)) : RideGauge::kMissing;
}

}  // namespace core
