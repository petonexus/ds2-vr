// How high the player's feet stand in the world, as of the camera's last frame. From any thread.
#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace ds2 {

class FeetHeight {
public:
    static constexpr std::uint64_t kStale = 250;  // ms
    // With every frame of play, `now` in ms. Nothing without a body, and while the eyes float out of it: then it lies somewhere else.
    static void Tell(std::optional<double> at, std::uint64_t now) {
        last_.store(at.value_or(std::numeric_limits<double>::quiet_NaN()), std::memory_order_relaxed);
        told_.store(now, std::memory_order_relaxed);
    }
    // Nor in a scene of the game, which has a camera of its own, maybe on other ground: nobody tells it then.
    static std::optional<double> Of(std::uint64_t now) {
        const double at = last_.load(std::memory_order_relaxed);
        return std::isfinite(at) && now < told_.load(std::memory_order_relaxed) + kStale ? std::optional(at) : std::nullopt;
    }

private:
    static inline std::atomic<double> last_ = std::numeric_limits<double>::quiet_NaN();
    static inline std::atomic<std::uint64_t> told_ = 0;
};

}  // namespace ds2
