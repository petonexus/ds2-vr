// Lateral distance from the headset to each controller, in centimetres.
// An empty pair keeps the original gesture for someone who has never measured.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>

namespace core {

struct ArmReach {
    std::array<int, 2> cm{};
    static constexpr int kMin = 40, kMax = 105;

    constexpr bool measured() const {
        return cm[0] >= kMin && cm[0] <= kMax && cm[1] >= kMin && cm[1] <= kMax;
    }

    // Start at 60% and stay at 50%, rounded to the centimetre shown in the panel.
    // Both hands reached 35 cm together in ordinary play. Keep entry beyond that.
    constexpr int OutCm(std::size_t side, bool holding = false) const {
        if (!measured()) return holding ? 38 : 45;
        return holding ? std::max(31, (cm[side] + 1) / 2) : std::max(36, (cm[side] * 6 + 5) / 10);
    }
    bool operator==(const ArmReach&) const = default;
};

}  // namespace core
