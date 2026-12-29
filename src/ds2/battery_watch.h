#pragma once

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>

#include "core/json.h"
#include "core/ride_gauge.h"
#include "decima/ride_battery.h"

namespace ds2 {

inline const char* BatteryStatus(decima::BatteryState state) {
    using enum decima::BatteryState;
    switch (state) {
        case Tables: return "tables";
        case Vehicle: return "vehicle";
        case Driver: return "driver";
        case Battery: return "battery";
        case Value: return "value";
        case Changed: return "changed";
        case Ready: return "ready";
        default: return "not driving";
    }
}

inline core::RideGauge BatteryGauge(const decima::RideBattery& sample) {
    if (sample.state != decima::BatteryState::Ready) return {};
    const auto percent = core::BatteryPercent(sample.level, sample.maximum);
    if (percent == core::RideGauge::kMissing) return {};
    return {percent, sample.charging, sample.dead > 0 || !percent};
}

// The battery on the wrist while the player drives. Read ten times a second. Another vehicle or another driver starts over, and
// leaving the cab, a menu or a load drops the value at once. For the status, the last reading in a cab stays with its age, so that
// a later report still names the reason. One thread follows, any thread asks for the report.
class BatteryWatch {
public:
    core::RideGauge Follow(std::uint64_t now, const std::optional<decima::DrivenSample>& ride, auto read) {
        driving_.store(ride.has_value(), std::memory_order_relaxed);
        asked_.store(now, std::memory_order_relaxed);
        if (!ride) {
            entity_ = nullptr;
            gauge_ = {};
        } else if (ride->entity != entity_ || ride->driver != driver_ || now < at_ || now - at_ >= 100) {
            entity_ = ride->entity;
            driver_ = ride->driver;
            at_ = now;
            const auto sample = read(*ride);
            gauge_ = BatteryGauge(sample);
            last_.store(sample, std::memory_order_relaxed);
            read_.store(now, std::memory_order_release);
        }
        return gauge_;
    }
    void Drew() { ++frames_; }  // a frame showed it

    std::string Json(std::uint64_t now) const {
        const auto read = read_.load(std::memory_order_acquire), asked = asked_.load(std::memory_order_relaxed);
        const auto sample = last_.load(std::memory_order_relaxed);
        const auto gauge = BatteryGauge(sample);
        core::Json json;
        json.Add("source", "vehicle entity").Add("driving", driving_.load(std::memory_order_relaxed))
            .Add("state", BatteryStatus(sample.state)).Add("frames", frames_.load());
        if (asked && now >= asked) json.Add("asked_ms", now - asked);
        if (read && now >= read) json.Add("age_ms", now - read).Add("vehicle", sample.bike ? "motorcycle" : "truck");
        if (gauge.Visible())
            json.Add("percent", static_cast<unsigned>(gauge.percent)).Add("level", sample.level).Add("maximum", sample.maximum)
                .Add("extra", sample.extra).Add("dead_s", sample.dead).Add("charging", gauge.charging).Add("empty", gauge.empty);
        return json.Text();
    }

private:
    const void* entity_ = nullptr;
    std::uintptr_t driver_ = 0;
    std::uint64_t at_ = 0;
    core::RideGauge gauge_{};
    std::atomic<decima::RideBattery> last_{};
    std::atomic<std::uint64_t> read_ = 0, asked_ = 0, frames_ = 0;
    std::atomic<bool> driving_ = false;
};

inline BatteryWatch& WristBattery() {
    static BatteryWatch watch;
    return watch;
}

// The battery of the truck or motorcycle the local player drives now, or a missing one. From the thread that draws the wrist.
core::RideGauge FollowBattery(std::uint64_t now);

}  // namespace ds2
