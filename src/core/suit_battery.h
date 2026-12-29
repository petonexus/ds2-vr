#pragma once

#include <cstdint>

#include "core/ride_gauge.h"

namespace core {

// The battery the player carries, which feeds what is worn. The lights of the suit and the rings on the gloves show it by
// colour alone, so the wrist says the same with a number. It is not stamina.
struct SuitBattery {
    enum class Light : std::uint8_t { Blue, Yellow, Red, Green };
    std::uint16_t percent = RideGauge::kMissing;
    Light light = Light::Blue;
    bool Visible() const { return percent != RideGauge::kMissing; }
    bool operator==(const SuitBattery&) const = default;
};

}  // namespace core
