#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

#include "core/ui_language.h"
#include "core/wrist_orders.h"

namespace ds2 {

enum class WristBlock { Context, Tracking, Action, Pose, Actor, Equipment, Resource, Count };

struct WristMonitorSample {
    core::UiLanguage language{};
    std::uint64_t at = 0, read_at = 0;
};

struct WristDetailsSample {
    core::UiLanguage language{};
    std::uint64_t at = 0, orders_read_at = 0, cargo_read_at = 0;
    unsigned actions = 0, destinations = 0;
    bool goal = false;
    core::WristCargo cargo{};
};

// Only the session thread writes these observations. Submitted samples contain no mission text or identifiers.
class WristTrace {
public:
    void Reset();
    void Observe(std::uint64_t ms, WristBlock block, std::optional<std::uint64_t> age, bool valid, bool submitted);
    void Page() { ++page_changes_; }
    void Loupe(unsigned tile);
    void ReadCost(std::uint64_t us) { ++reads_; read_us_ += us; }
    void Submitted(const WristMonitorSample& sample);
    void Submitted(const WristDetailsSample& sample);
    std::string Json() const;

private:
    static constexpr std::uint64_t kNone = UINT64_MAX;
    std::atomic<std::uint64_t> first_eligible_ = kNone, first_valid_ = kNone, first_submitted_ = kNone, age_ = kNone;
    std::atomic<std::uint64_t> gestures_ = 0, gesture_at_ = kNone, gesture_valid_ = kNone, gesture_submitted_ = kNone;
    std::atomic<std::uint64_t> eligible_ = 0, submitted_ = 0, no_data_ = 0, no_submit_ = 0, reads_ = 0, read_us_ = 0;
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(WristBlock::Count)> blocks_{};
    std::atomic<std::uint64_t> page_changes_ = 0, loupe_open_ = 0, loupe_close_ = 0, loupe_move_ = 0;
    unsigned tile_ = 0;
    bool eligible_before_ = false;
    mutable std::mutex samples_lock_;
    WristMonitorSample monitor_;
    WristDetailsSample details_;
};

}  // namespace ds2
