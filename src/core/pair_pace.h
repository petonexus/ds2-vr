// Optional pacing of real stereo pairs, one every two refreshes or fewer. All times except the OpenXR period are QPC seconds.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace core {

// Chosen before the session opens. Only the option for the current OpenXR period applies.
inline std::atomic<bool> triple_at_72 = false;
inline std::atomic<bool> quad_at_80 = false;
inline void TripleAt72(bool on) { triple_at_72 = on; }
inline void QuadAt80(bool on) { quad_at_80 = on; }

// Use the same nominal rate for the headset controls and pacing. An external layer
// may supply a game period much longer than a headset refresh.
inline unsigned HeadsetHz(std::int64_t period) {
    if (period < 6'600'000 || period > 14'300'000) return 0;
    return static_cast<unsigned>((1'000'000'000 + period / 2) / period);
}

// The refreshes of the display for one pair when the mod makes the frames in between: about 30 pairs a second, which a game
// that manages fewer than 45 can hold.
inline unsigned RefreshesPerPair(std::int64_t refresh_ns) {
    if (refresh_ns < 4'000'000 || refresh_ns > 20'000'000) return 2;
    const auto hz = HeadsetHz(refresh_ns);
    if (hz == 72 && triple_at_72.load(std::memory_order_relaxed)) return 3;
    if (hz == 80 && quad_at_80.load(std::memory_order_relaxed)) return 4;
    return static_cast<unsigned>(std::max(2l, std::lround(1.0e9 / (30.0 * static_cast<double>(refresh_ns)))));
}

struct PairPulse {
    double at = 0, refresh = 0;
    unsigned every = 2;  // refreshes of the display for one pair

    static PairPulse From(double sent, std::int64_t nanoseconds, unsigned every = 2) {
        // Typical displays run at 72 to 144 Hz. A runtime may already report a longer reprojection period.
        if (!std::isfinite(sent) || sent <= 0 ||
            nanoseconds < 6'600'000 || nanoseconds > 14'300'000) return {};
        return {sent, static_cast<double>(nanoseconds) * 1e-9, every};
    }

    unsigned Limit(double now) const {
        if (!refresh || !(now >= at && now - at <= 4 * refresh)) return 0;
        return static_cast<unsigned>(std::lround(1 / (every * refresh)));
    }
};

// At 45/90 two images taken exactly two display periods apart can still arrive
// on opposite sides of a display boundary. Adjust only the camera phase, never
// the period, poses or counts. A steady age of one or three ticks needs no help.
class PairPhase {
public:
    int Presented(std::uint64_t id, std::int64_t display, std::int64_t source,
                  std::int64_t period, std::uint64_t space) {
        if (!id || period < 11'050'000 || period > 11'170'000 ||
            source <= 0 || display <= source || display - source > 5 * period) {
            *this = {};
            return 0;
        }
        if (space != space_ || id < id_ || display <= display_ || display - display_ > 4 * period)
            *this = {};
        if (id == id_) return adjustment_;
        const auto ticksApart = [period](std::int64_t delta, int slots) {
            return delta > 0 && std::abs(delta - slots * period) <= period / 20;
        };
        const auto age = display - source;
        if (id_ && id == id_ + 1 && ticksApart(source - source_, 2) && ticksApart(display - display_, 3)) {
            // A one-then-two-tick age has just missed the earlier slot.
            // A two-then-three transition needs more render time instead.
            if (ticksApart(display_ - source_, 1) && ticksApart(age, 2)) adjustment_ = std::min(1250, adjustment_ + 125);
            if (ticksApart(display_ - source_, 2) && ticksApart(age, 3)) adjustment_ = std::max(-1250, adjustment_ - 125);
        }
        id_ = id;
        display_ = display;
        source_ = source;
        space_ = space;
        return adjustment_;
    }
private:
    std::uint64_t id_ = 0, space_ = 0;
    std::int64_t display_ = 0, source_ = 0;
    int adjustment_ = 0;
};

class PairPace {
public:
    // Recovery is bounded from the last measured wakeup, even if the OS
    // returned late. Keep the display deadline on its own time line.
    void AfterWait(double woke) {
        if (woke - last_ >= 2 * previous_) next_ = 0;
        else if (woke > last_) last_ = woke;
    }

    double Wait(double now, PairPulse pulse, int phase_us = 0) {
        if (!pulse.Limit(now)) {
            next_ = 0;
            return 0;
        }
        const double period = pulse.every * pulse.refresh;
        // Detect a stall by the gap between cameras. Many individually slow cameras
        // can slip a whole pair behind the deadline without a single missed update.
        if (!next_ || now - last_ >= 2 * period || last_ - now > period * .2 ||
            std::abs(period - previous_) > period * .02) {
            trend_ = 0;
            previous_ = period;
            last_ = now;
            next_ = now + period;
            return 0;
        }
        // On a 90 Hz display the game sampled a fresh head and the GPU had time to finish when the
        // camera followed the pose by about 3 ms. Ease towards it without chasing a single late tick.
        const double aim = .0031 + .000001 * std::clamp(phase_us, -1250, 1250);
        const double error = std::remainder(pulse.at + aim - next_, pulse.refresh);
        // The notification follows input processing. Alternating small changes
        // in that cost need not move the camera with them. After four notices
        // on the same side the display clock itself may have changed phase.
        trend_ = error > 0 ? std::clamp(trend_ + 1, 1, 4) : error < 0 ? std::clamp(trend_ - 1, -4, -1) : 0;
        const double jitter = std::clamp(error, -.001, .001);
        const double filtered = std::abs(trend_) == 4 ? .25 * error : jitter / 16 + .5 * (error - jitter);
        // Never filter an overload or defer a late camera to follow the clock.
        next_ += std::clamp(now < next_ ? filtered : error, -.00045, .00045);
        // Drop whole slots on prolonged overload, preserving the phase of the display.
        // Retain at most two periods of drift, never a queue of pictures or poses.
        const double excess = now - next_ - 2 * period;
        if (excess > 0) next_ += period * std::ceil(excess / period);
        // Recover gradually. A late camera must not be followed by a burst of nearly
        // simultaneous poses when the next view happens to cost much less.
        const double target = std::max(next_, last_ + period * .875);
        const double delay = std::clamp(target - now, 0.0, period);
        last_ = now + delay;
        next_ += period;
        previous_ = period;
        return delay;
    }

private:
    int trend_ = 0;
    double previous_ = 0, next_ = 0, last_ = 0;
};

}  // namespace core
