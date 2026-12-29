// A card measurement may override the effective scale briefly without changing the player's scale.
#pragma once

#include <atomic>
#include <cstdint>

namespace core {

inline constexpr std::uint64_t kMeasureScaleMs = 1500;
inline std::atomic<std::uint64_t> measure_scale{};

inline void SetMeasureEyeScale(std::uint64_t now, unsigned percent) noexcept {
    measure_scale.store(percent == 80 || percent == 100 ? ((now + kMeasureScaleMs) << 8) | percent : 0,
                        std::memory_order_relaxed);
}

inline float MeasureEyeScale(std::uint64_t now) noexcept {
    const auto lease = measure_scale.load(std::memory_order_relaxed);
    return now < (lease >> 8) ? static_cast<float>(lease & 255) / 100 : 0;
}

}  // namespace core
