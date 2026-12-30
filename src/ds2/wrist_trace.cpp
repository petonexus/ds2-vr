#include "ds2/wrist_trace.h"

#include <cmath>

#include "core/json.h"

namespace ds2 {
namespace {

std::string SampleJson(const WristMonitorSample& sample) {
    if (!sample.at) return "null";
    return core::Json().Add("language", core::LanguageCode(sample.language)).Add("submitted_tick_ms", sample.at)
        .Raw("read_tick_ms", sample.read_at ? std::to_string(sample.read_at) : "null").Text();
}

std::string SampleJson(const WristDetailsSample& sample) {
    if (!sample.at) return "null";
    const auto number = [](const auto value) { return value && std::isfinite(*value) ? std::to_string(*value) : "null"; };
    const auto gauge = sample.cargo.Gauge();
    return core::Json().Add("language", core::LanguageCode(sample.language)).Add("submitted_tick_ms", sample.at)
        .Raw("orders_read_tick_ms", sample.orders_read_at ? std::to_string(sample.orders_read_at) : "null")
        .Raw("cargo_read_tick_ms", sample.cargo_read_at ? std::to_string(sample.cargo_read_at) : "null")
        .Add("goal", sample.goal).Add("actions", sample.actions).Add("destinations", sample.destinations)
        .Raw("backpack", number(sample.cargo.pieces[0])).Raw("left", number(sample.cargo.pieces[1]))
        .Raw("right", number(sample.cargo.pieces[2])).Raw("weight_kg", number(sample.cargo.weight))
        .Raw("capacity_kg", number(sample.cargo.capacity)).Raw("warning_at_kg", number(sample.cargo.warning_at))
        .Raw("weight_state", gauge ? std::to_string(static_cast<unsigned>(*gauge)) : "null").Text();
}

}  // namespace

void WristTrace::Reset() {
    first_eligible_ = first_valid_ = first_submitted_ = age_ = kNone;
    gesture_at_ = gesture_valid_ = gesture_submitted_ = kNone;
    gestures_ = 0;
    eligible_ = submitted_ = no_data_ = no_submit_ = reads_ = read_us_ = 0;
    for (auto& block : blocks_) block = 0;
    page_changes_ = loupe_open_ = loupe_close_ = loupe_move_ = 0;
    tile_ = 0;
    eligible_before_ = false;
    const std::lock_guard lock(samples_lock_);
    monitor_ = {};
    details_ = {};
}

void WristTrace::Submitted(const WristMonitorSample& sample) {
    const std::lock_guard lock(samples_lock_);
    monitor_ = sample;
}

void WristTrace::Submitted(const WristDetailsSample& sample) {
    const std::lock_guard lock(samples_lock_);
    details_ = sample;
}

void WristTrace::Observe(std::uint64_t ms, WristBlock block, std::optional<std::uint64_t> age, bool valid, bool submitted) {
    age_ = age.value_or(kNone);
    if (block != WristBlock::Count) {
        ++blocks_[static_cast<std::size_t>(block)];
        // Resource creation can delay a visible monitor after the first eligible gesture.
        if (block != WristBlock::Resource) {
            eligible_before_ = false;
            return;
        }
    }
    if (!eligible_before_) {
        gesture_at_ = ms;
        gesture_valid_ = gesture_submitted_ = kNone;
        ++gestures_;
        eligible_before_ = true;
    }
    if (first_eligible_ == kNone) first_eligible_ = ms;
    ++eligible_;
    if (valid) {
        if (first_valid_ == kNone) first_valid_ = ms;
        if (gesture_valid_ == kNone) gesture_valid_ = ms - gesture_at_;
    } else {
        ++no_data_;
    }
    if (submitted) {
        if (first_submitted_ == kNone) first_submitted_ = ms;
        if (gesture_submitted_ == kNone) gesture_submitted_ = ms - gesture_at_;
        ++submitted_;
    } else {
        ++no_submit_;
    }
}

void WristTrace::Loupe(unsigned tile) {
    if (tile == tile_) return;
    if (!tile_) ++loupe_open_;
    else if (!tile) ++loupe_close_;
    else ++loupe_move_;
    tile_ = tile;
}

std::string WristTrace::Json() const {
    const auto tick = [](std::uint64_t ms) { return ms == kNone ? std::string("null") : std::to_string(ms); };
    constexpr const char* labels[]{"context", "tracking", "action", "pose", "actor", "equipment", "resource"};
    static_assert(std::size(labels) == static_cast<std::size_t>(WristBlock::Count));
    core::Json blocked;
    for (std::size_t i = 0; i < blocks_.size(); ++i) blocked.Add(labels[i], blocks_[i].load());
    WristMonitorSample monitor;
    WristDetailsSample details;
    {
        const std::lock_guard lock(samples_lock_);
        monitor = monitor_;
        details = details_;
    }
    return core::Json().Raw("first_eligible_ms", tick(first_eligible_)).Raw("first_valid_ms", tick(first_valid_))
        .Raw("first_submitted_ms", tick(first_submitted_)).Raw("age_ms", tick(age_))
        .Add("gestures", gestures_.load()).Raw("last_gesture_ms", tick(gesture_at_))
        .Raw("last_gesture_valid_after_ms", tick(gesture_valid_)).Raw("last_gesture_submitted_after_ms", tick(gesture_submitted_))
        .Add("eligible", eligible_.load()).Add("submitted", submitted_.load()).Add("no_data", no_data_.load())
        .Add("no_submit", no_submit_.load()).Add("reads", reads_.load()).Add("read_us", read_us_.load())
        .Add("page_changes", page_changes_.load()).Add("loupe_open", loupe_open_.load()).Add("loupe_close", loupe_close_.load())
        .Add("loupe_move", loupe_move_.load()).Raw("blocked", blocked.Text())
        .Raw("last_monitor", SampleJson(monitor)).Raw("last_details", SampleJson(details)).Text();
}

}  // namespace ds2
