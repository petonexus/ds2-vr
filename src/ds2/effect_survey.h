// A development sample of particle state checks. Count what the original job saw,
// including effects that it rejected. No resource lookups or changes to the result.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

#include "core/json.h"

namespace ds2 {

class EffectSurvey {
public:
    // Keep workers on separate locks. Addresses can collide or be reused, and jobs
    // can straddle frames. Count only exact repeats of the observed address and frame.
    void Count(const std::atomic<std::uint64_t>& active, std::uint64_t token, const void* instance,
               std::int32_t frame, std::int32_t cameras, bool running) {
        const auto key = reinterpret_cast<std::uintptr_t>(instance);
        // Fold disjoint groups of 13 bits into the 64 x 128 table. Adjacent
        // instances may be hundreds of bytes apart at a power-of-two stride.
        const auto index = (key >> 4) ^ (key >> 17) ^ (key >> 30) ^ (key >> 43);
        auto& part = parts_[index % parts_.size()];
        const std::lock_guard guard(part.lock);
        if (active.load(std::memory_order_relaxed) != token) return;
        auto& counts = part.counts;
        ++counts.calls;
        if (running) ++counts.running;
        ++counts.cameras[cameras <= 0 ? 0 : cameras == 1 ? 1 : cameras == 2 ? 2 : 3];
        if (!key) {
            ++counts.missing;
            return;
        }
        // A second pass and the first jobs of the next frame can overlap. Keep the
        // last two distinct frames of each instance, even when they arrive in reverse.
        Last* slot = nullptr;
        for (std::size_t i = 0; i < 16; ++i) {
            auto& old = part.recent[(index / parts_.size() + i * (i + 1) / 2) % part.recent.size()];
            if (!old.key) {
                slot = &old;
                break;
            }
            if (old.key != key) {
                if (old.now.frame != frame && old.before.frame != frame && (!slot || old.used < slot->used)) slot = &old;
                continue;
            }
            if (old.now.frame == frame || old.before.frame == frame) {
                ++counts.repeats;
                if ((old.now.frame == frame ? old.now : old.before).cameras == cameras) ++counts.same_count;
            } else if (old.now.frame != old.before.frame) {
                ++counts.recycled;
            }
            if (old.now.frame != frame) old.before = old.now;
            old.now = {frame, cameras};
            old.used = counts.calls;
            return;
        }
        if (slot) {
            if (slot->key) ++counts.recycled;
            *slot = {key, {frame, cameras}, {frame, cameras}, counts.calls};
        } else {
            ++counts.untracked;
        }
    }

    // The caller disarms the survey first. No addresses or frame identifiers leave the table.
    std::string Finish(std::uint64_t elapsed) {
        Counts total{};
        for (auto& part : parts_) {
            const std::lock_guard guard(part.lock);
            const auto& row = part.counts;
            total.calls += row.calls;
            total.running += row.running;
            total.missing += row.missing;
            total.repeats += row.repeats;
            total.same_count += row.same_count;
            total.untracked += row.untracked;
            total.recycled += row.recycled;
            for (std::size_t i = 0; i < total.cameras.size(); ++i) total.cameras[i] += row.cameras[i];
            part.counts = {};
            part.recent = {};
        }
        return core::Json().Add("ok", true).Add("listening", false).Add("window_ms", elapsed).Add("calls", total.calls).Add("running", total.running)
            .Add("one_camera", total.cameras[1]).Add("two_cameras", total.cameras[2]).Add("more_cameras", total.cameras[3])
            .Add("unknown_cameras", total.cameras[0]).Add("unkeyed", total.missing).Add("same_instance_frame", total.repeats)
            .Add("also_same_camera_count", total.same_count).Add("untracked", total.untracked).Add("recycled", total.recycled).Text();
    }

private:
    struct Observation {
        std::int32_t frame, cameras;
    };
    struct Last {
        std::uintptr_t key;
        Observation now, before;
        std::uint64_t used;
    };
    struct Counts {
        std::uint64_t calls, running, missing, repeats, same_count, untracked, recycled;
        std::array<std::uint64_t, 4> cameras;
    };
    struct Part {
        std::mutex lock;
        Counts counts{};
        std::array<Last, 128> recent{};
    };
    std::array<Part, 64> parts_;
};

}  // namespace ds2
