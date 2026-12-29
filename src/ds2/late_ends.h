// The frames that the runtime kept in xrEndFrame for longer than a refresh, for `vr status`: the headset gets nothing new meanwhile.
// His runtime (VirtualDesktopXR) waits there until its own thread is through with the frame before. So once the card has finished the
// mod's work of that frame, what it waits for is its server or the link to the headset, not the mod.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <string>

#include "core/json.h"
#include "ds2/qpc.h"

namespace ds2 {

// The XR thread alone writes, any thread reads.
class LateEnds {
public:
    // Once for each frame. `ticks`: of QpcTicks, inside the call. `refresh` in nanoseconds. `behind`: just before it the card was still
    // at the mod's work of the frame before.
    void Saw(std::int64_t ticks, std::int64_t refresh, bool behind, std::uint64_t now_ms) noexcept {
        const auto us = static_cast<std::int64_t>(static_cast<double>(ticks) * 1e6 / static_cast<double>(QpcFrequency()));
        if (refresh <= 0 || us * 1000 <= refresh) return;
        ++count_;
        us_ += us;
        longest_us_ = std::max(longest_us_.load(), us);
        behind_ += behind;
        tick_ms_ = now_ms;
    }
    void Reset() noexcept { count_ = behind_ = tick_ms_ = 0, us_ = longest_us_ = 0; }
    std::string Json() const {
        return core::Json().Add("count", count_.load()).Add("ms", static_cast<double>(us_.load()) * 1e-3)
            .Add("longest_ms", static_cast<double>(longest_us_.load()) * 1e-3).Add("card_behind", behind_.load()).Add("tick_ms", tick_ms_.load()).Text();
    }

private:
    std::atomic<std::uint64_t> count_ = 0, behind_ = 0, tick_ms_ = 0;
    std::atomic<std::int64_t> us_ = 0, longest_us_ = 0;
};

}  // namespace ds2
