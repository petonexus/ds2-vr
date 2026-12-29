// Rounded readings for the watch. A missing gauge has no bar or label. Zero is an actual reading.
#pragma once

#include <cstdint>

namespace core {

enum class StaminaState : std::uint32_t { Unknown, Normal, Water, Cold, Heat };

struct Vitals {
    static constexpr std::uint8_t kMissing = 255;
    std::uint8_t blood = kMissing, stamina = kMissing, breath = kMissing, ceiling = kMissing;
    StaminaState condition = StaminaState::Unknown;
    bool Visible() const { return blood <= 100 || stamina <= 100 || breath <= 100; }
    bool operator==(const Vitals&) const = default;
};

}  // namespace core
