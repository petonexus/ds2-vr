// Bounded input from an explicitly enabled development XR session.
#pragma once

#include <cstdint>
#include <optional>

namespace core {

struct PadStick {
    std::int16_t x = 0, y = 0;
    bool operator==(const PadStick&) const = default;
};

struct PadSticks {
    PadStick left, right;
    bool operator==(const PadSticks&) const = default;
};

// The bits of an Xbox controller, as XInput numbers them.
enum PadButton : std::uint16_t {
    kPadUp = 0x1, kPadDown = 0x2, kPadLeft = 0x4, kPadRight = 0x8,
    kPadStart = 0x10, kPadBack = 0x20, kPadLeftStick = 0x40, kPadRightStick = 0x80, kPadLeftShoulder = 0x100, kPadRightShoulder = 0x200,
    kPadA = 0x1000, kPadB = 0x2000, kPadX = 0x4000, kPadY = 0x8000,
    // No button of a controller: beside kPadStart it says that this press opens no menu, so the camera is not given back for it.
    // The game never sees it (loader/live/pad.cpp).
    kPadKeepsView = 0x800,
};

struct PadKeys {
    std::uint16_t buttons = 0;
    std::uint8_t left_trigger = 0, right_trigger = 0;
    bool operator==(const PadKeys&) const = default;
};

struct PadSample {
    std::uint64_t time = 0;
    PadSticks sticks;
    PadKeys keys{};
};

class PadLease {
public:
    static constexpr std::uint64_t max_duration = 120'000;
    static constexpr std::uint64_t sample_lifetime = 150;

    std::uint64_t Begin(std::uint64_t now, std::uint64_t duration) {
        if (InUse(now) || !duration || duration > max_duration) return 0;
        if (++generation_ == 0) ++generation_;
        since_ = renewed_ = now;
        duration_ = duration;
        latest_.reset();
        return generation_;
    }

    // Each sample renews the whole duration, so a session lasts as long as its samples come.
    bool InUse(std::uint64_t now) const { return now >= renewed_ && now - renewed_ < duration_; }

    bool Sample(std::uint64_t id, std::uint64_t now, PadSample sample) {
        if (!InUse(now) || id != generation_ || sample.time < since_ || sample.time > now ||
            now - sample.time >= sample_lifetime || (latest_ && sample.time <= latest_->time)) return false;
        latest_ = sample;
        renewed_ = now;
        return true;
    }

    bool Fresh(std::uint64_t now) const {
        return InUse(now) && latest_ && now >= latest_->time && now - latest_->time < sample_lifetime;
    }

    bool End(std::uint64_t id, std::uint64_t now) {
        if (!InUse(now) || id != generation_) return false;
        Cancel();
        return true;
    }

    void Cancel() {
        duration_ = 0;
        latest_.reset();
    }

    PadSticks Merge(std::uint64_t now, PadSticks physical, int left_dead_zone, int right_dead_zone) const {
        if (!Fresh(now)) return physical;
        return {Choose(physical.left, latest_->sticks.left, left_dead_zone),
                Choose(physical.right, latest_->sticks.right, right_dead_zone)};
    }

    // Held keys add to the physical ones and let go as soon as the samples stop.
    PadKeys Keys(std::uint64_t now) const { return Fresh(now) ? latest_->keys : PadKeys{}; }

private:
    static PadStick Choose(PadStick physical, PadStick xr, int dead_zone) {
        const std::int64_t x = physical.x, y = physical.y, radius = dead_zone;
        return xr == PadStick{} || x * x + y * y > radius * radius ? physical : xr;
    }

    std::uint64_t generation_ = 0;
    std::uint64_t since_ = 0, renewed_ = 0, duration_ = 0;
    std::optional<PadSample> latest_;
};

}  // namespace core
