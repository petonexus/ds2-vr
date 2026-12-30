// One writer (the XR thread), with lifetime counters available between status polls.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <optional>

#include "ds2/hitch_log.h"
#include "ds2/pair_load.h"

namespace ds2 {

struct PairIntervals {
    std::uint64_t id = 0;
    std::int64_t present = 0, display = 0, interrupted = 0;
    bool adjacent = false;
};

// These display-clock statistics explain the strict 33.33 ms gate, never replace it.
// The source time is the prediction attached to the pose the renderer actually used.
struct DisplayPulses {
    using Count = std::atomic<std::uint64_t>;
    using Histogram = std::array<Count, 8>;  // nearest refresh count, 7 includes larger values
    Histogram spacing{}, age{}, repeat_age{};
    Count unknown = 0, returns = 0, last_pause = 0, longest_pause = 0;
    void Reset() {
        for (auto* bins : {&spacing, &age, &repeat_age}) {
            for (auto& bin : *bins) bin.store(0, std::memory_order_relaxed);
        }
        unknown = returns = last_pause = longest_pause = 0;
    }

    static void Record(Histogram& bins, std::int64_t delta, std::int64_t period) {
        const auto pulses = delta / period + (delta % period > (period - 1) / 2);
        const auto bin = std::min(static_cast<std::uint64_t>(pulses), std::uint64_t{7});
        bins[bin].fetch_add(1, std::memory_order_relaxed);
    }

    void Pause(std::int64_t elapsed) {
        ++returns;
        const auto gap = static_cast<std::uint64_t>(elapsed);
        last_pause = gap;
        if (gap > longest_pause.load(std::memory_order_relaxed)) longest_pause = gap;
    }
};

struct ProjectionCounts {
    DisplayPulses pulses;
    HitchLog hitches;
    std::atomic<std::uint64_t> unique = 0, reused = 0, flat = 0, invalid = 0;
    std::atomic<std::uint64_t> intervals = 0, present_gaps = 0, projection_gaps = 0, errors = 0;

    void Reset() {
        pulses.Reset();
        hitches.Reset();
        unique = reused = flat = invalid = 0;
        intervals = present_gaps = projection_gaps = errors = 0;
    }

    void Break(PairIntervals& last) {
        ++flat;
        if (last.display > 0) last.interrupted = last.display;
        last.adjacent = false;
    }

    // The optional counter shares this clock with the hitch log. A zero starts a new sequence.
    std::optional<std::int64_t> Submit(PairIntervals& last, std::uint64_t id, std::int64_t present, std::int64_t display,
                                       std::int64_t frequency, bool tracked, std::int64_t period = 0, std::int64_t source = 0) {
        if (!id || id < last.id || !tracked) ++invalid;
        const auto age = [&](bool valid_clock) {
            if (period <= 0) return;
            if (!valid_clock || !tracked || !id || id < last.id || source <= 0 || source > display) ++pulses.unknown;
            else DisplayPulses::Record(id == last.id ? pulses.repeat_age : pulses.age, display - source, period);
        };
        if (id <= last.id) {
            age(display >= last.display);
            ++reused;
            return {};
        }
        ++unique;
        // Native Present is stamped on entry, the display time is predicted by xrWaitFrame.
        // Never subtract one clock from the other or count a repeat as a new interval.
        if (frequency <= 0 || present <= last.present || display <= last.display) {
            ++errors;
            // Keep both last good clocks for the next monotonicity check, but do not measure across the break.
            age(false);
            last.id = id;
            last.adjacent = false;
            return {};
        }
        age(true);
        if (last.interrupted) pulses.Pause(display - last.interrupted);
        if (last.adjacent) {
            ++intervals;
            if (period > 0) DisplayPulses::Record(pulses.spacing, display - last.display, period);
            // 33.33 ms on each clock. Compute the threshold in ticks so equality is accepted.
            if (present - last.present > frequency / 100000 * 3333 + frequency % 100000 * 3333 / 100000) ++present_gaps;
            if (display - last.display > 33330000) ++projection_gaps;
        }
        const auto number = GamePairLoad().Seen(present, display, last.adjacent ? last.present : 0);
        hitches.Pair(last.adjacent, display - last.display, last.present, present, number);
        const auto gap = last.adjacent ? display - last.display : 0;
        last = {id, present, display, 0, true};
        return gap;
    }
};

}  // namespace ds2
