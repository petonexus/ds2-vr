// The time a smooth turn integrates over.
//
// GetTickCount64 moves in steps of about 16 ms. At 90 Hz one headset frame then sees none of a step and the next sees two, so
// a steady stick turns in uneven quanta: the stutter. The display time the headset gives each frame is even, so it carries the
// turn whenever this frame and the one before it have one.
#pragma once

#include <algorithm>
#include <cstdint>

namespace core {

class TurnClock {
public:
    struct Interval {
        float seconds = 0;        // never more than the longest step a turn may take
        bool continuous = false;  // false after a stall or a clock that went back: a held stick must be released first
    };
    static constexpr std::uint64_t kLongestMs = 100;

    // `tick_ms` is the game's clock. `display_ns` is when the headset shows the frame, zero when it is not known.
    Interval Advance(std::uint64_t tick_ms, std::int64_t display_ns) {
        const std::uint64_t elapsed = tick_ms - tick_;  // wraps when the tick goes back, which also breaks continuity
        Interval step{static_cast<float>(std::min(elapsed, kLongestMs)) / 1000, elapsed <= kLongestMs};
        if (display_ns > 0 && display_ > 0) {
            const auto gap = display_ns - display_;
            // One clock decides. A repeated display time is no time at all, and the tick is not asked again.
            if (tick_ms < tick_ || gap < 0) step = {0, false};
            else if (gap > static_cast<std::int64_t>(kLongestMs) * 1'000'000) step = {kLongestMs / 1000.f, false};
            else step = {static_cast<float>(static_cast<double>(gap) / 1e9), true};
        }
        tick_ = tick_ms;
        display_ = std::max<std::int64_t>(display_ns, 0);  // with none, the next frame has nothing to measure from
        return step;
    }

private:
    std::uint64_t tick_ = 0;
    std::int64_t display_ = 0;
};

}  // namespace core
