#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

namespace ds2 {

// The clock that pictures and poses are stamped with, in its own ticks and in seconds.
inline std::int64_t QpcTicks() {
    LARGE_INTEGER now{};
    return QueryPerformanceCounter(&now) ? now.QuadPart : 0;
}

inline std::int64_t QpcFrequency() {
    static const auto frequency = [] {
        LARGE_INTEGER ticks{};
        QueryPerformanceFrequency(&ticks);
        return ticks.QuadPart;
    }();
    return frequency;
}

inline double QpcSeconds() {
    return static_cast<double>(QpcTicks()) / static_cast<double>(QpcFrequency());
}

// The time the mod's own work takes in each of its hooks on the game's threads, without the game's own function that the
// hook calls: how many calls, how long in all and the longest, in ticks of QpcTicks. `time` reports them.
// CullRefresh is the exception: it is the game's own work, which the mod asked for.
enum class Timed : std::uint8_t {
    SourceSet, RecordProducer, CameraState, ViewContext, ToneMap, Colorize, HazeBlend, Interface,
    CullHistory, CullRefresh, DlssConstants, DlssEvaluate, DlssTags, Show, Count
};

struct HookTally {
    std::atomic<std::uint64_t> calls{0}, ticks{0}, longest{0};
};

inline std::array<HookTally, static_cast<std::size_t>(Timed::Count)>& HookTallies() {
    static std::array<HookTally, static_cast<std::size_t>(Timed::Count)> tallies;
    return tallies;
}

class HookTimer {
public:
    explicit HookTimer(Timed hook) noexcept : tally_(HookTallies()[static_cast<std::size_t>(hook)]), start_(QpcTicks()) {}
    ~HookTimer() {
        const auto spent = static_cast<std::uint64_t>(std::max<std::int64_t>(QpcTicks() - start_ - aside_, 0));
        ++tally_.calls;
        tally_.ticks += spent;
        for (auto longest = tally_.longest.load(); spent > longest && !tally_.longest.compare_exchange_weak(longest, spent);) {
        }
    }
    HookTimer(const HookTimer&) = delete;
    HookTimer& operator=(const HookTimer&) = delete;

    // The game's own work inside the hook, left out of its time.
    template <class Call>
    decltype(auto) Aside(Call&& call) {
        struct Back {
            HookTimer& timer;
            std::int64_t from;
            ~Back() { timer.aside_ += QpcTicks() - from; }
        } back{*this, QpcTicks()};
        return call();
    }

private:
    HookTally& tally_;
    std::int64_t start_, aside_ = 0;
};

}  // namespace ds2
