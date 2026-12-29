// The worst hitches of a session for `vr status`, each with what went on in the same moment.
// The XR thread alone writes the hitches. Any thread may note a refresh. Nobody waits and nothing is allocated.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

#include "core/frame_steps.h"

namespace ds2 {

// The game rebuilt the second eye's culling history because the mod asked it to. In ticks of QpcTicks.
void NoteCullRefresh(std::int64_t from, std::int64_t to) noexcept;

class HitchLog {
public:
    static constexpr std::size_t kKept = 16;
    static constexpr std::int64_t kShortest = 50'000'000;  // ns: a pair is due every 33 ms and is often one pulse late

    // Every new pair that was shown. `follows` is false after a menu, a fade or a broken clock: that gap is no hitch.
    // `shown` is the time since the last pair on the display's clock, `from` and `to` are when the game presented the two.
    void Pair(bool follows, std::int64_t shown, std::int64_t from, std::int64_t to, std::uint64_t number = 0) noexcept;
    // The longest step of the headset's loop before a frame. Until the next new pair, the longest of all is kept.
    void Step(core::LongestStep step) noexcept { step_.Merge(step); }
    void Reset() noexcept;  // while no pair is shown

    // A list, the longest first. `tick_ms` is on the clock of `now_ms`, GetTickCount64, as `sample_tick_ms` is.
    std::string Report(std::uint64_t now_ms) const;

private:
    enum Field { Shown, From, To, Refreshes, RefreshTicks, LongestRefresh, Reads, ReadBytes, Cpu, LongestOne, StepTicks, Number, Count };
    using Values = std::array<std::int64_t, Count>;
    struct Slot {
        std::atomic<std::uint32_t> turn{0};  // odd while it is written
        std::array<std::atomic<std::int64_t>, Count> values{};
    };
    // Of this process since it started. Its reads are the sign of the game loading.
    struct Activity {
        std::int64_t reads = 0, bytes = 0, cpu = 0;
    };
    static Activity Now() noexcept;
    static void Write(Slot& slot, const Values& values) noexcept;
    static bool Read(const Slot& slot, Values& values) noexcept;

    std::array<Slot, kKept> slots_{};
    Activity before_{};       // the XR thread's
    core::LongestStep step_;  // the same
    core::LongestStep untold_;  // of the pair before, when that one was not late: a runtime may move the display time on one frame later
};

}  // namespace ds2
