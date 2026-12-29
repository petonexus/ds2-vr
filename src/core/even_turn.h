// A smooth stick turn that moves the world by the same angle in every refresh of the headset.
//
// The turn is in the picture and not in its pose, so the headset cannot even it out as it does for a turn of the head. A picture holds
// the heading of the refresh that its head was asked for, and those lie three or four refreshes apart. What is shown lies between two
// such pictures by another clock, or is the same one again. In the session of 23 December 2026 a turn that went on by .62 degrees a
// refresh was seen in steps of .42 to .88 with the mod's own frames.
//
// The heading is known for every moment. So a picture that is seen at a moment is turned to the heading of one usual delay before it.
// What stands still in the room, the hands above all, turns with it: some tenths of a degree, a millimetre or two at arm's length.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace core {

class EvenTurn {
public:
    static constexpr float kMost = 2.5f;  // degrees: what the picture's margin has room for. A longer stop is seen as one.

    struct Moment {
        std::int64_t display = 0;  // nanoseconds: the refresh whose heading the picture holds
        float heading = 0;         // degrees
    };
    struct Look {
        float drawn = 0;  // the picture's own heading
        float even = 0;   // the one that it should have
        float turn = 0;   // degrees to turn it by
        float shown() const { return drawn + turn; }
    };

    // The stick has turned the player to `heading` for the refresh at `display`. Once for each head that is sent, still or turning.
    void Turned(std::int64_t display, float heading) {
        if (display <= newest().display) {
            if (display < newest().display) *this = {};
            else return;
        }
        // The smallest snap is 15 degrees: nothing leads from one side of it to the other.
        if (count_ && std::abs(std::remainder(heading - newest().heading, 360.f)) > kCut) *this = {};
        past_[count_++ % past_.size()] = {display, heading};
    }

    // `picture` is seen at `seen`. None while nobody can tell: no heading yet, a picture from long ago, one from before a snap.
    std::optional<Look> At(std::int64_t seen, Moment picture) {
        const double lag = Seconds(seen - picture.display), passed = Seconds(seen - last_);
        if (!count_ || picture.display <= 0 || !(lag > 0 && lag < kLongest)) return {};
        last_ = seen;
        if (!(delay_ > 0) || !(passed >= 0 && passed < kLongest)) delay_ = lag;
        else delay_ += (lag - delay_) * std::min(1., passed / kSettle);
        const auto even = HeadingAt(seen - static_cast<std::int64_t>(delay_ * 1e9));
        const float lacks = std::remainder(even.value_or(picture.heading) - picture.heading, 360.f);
        if (!even || !(std::abs(lacks) <= kCut)) return {};
        return Look{picture.heading, *even, std::abs(lacks) < kLeast ? 0 : std::clamp(lacks, -kMost, kMost)};
    }

    double delay() const { return delay_; }  // seconds

private:
    static constexpr double kLongest = .2;
    static constexpr double kSettle = .5;  // seconds: much slower than the unevenness, so that the delay itself does not move the world
    static constexpr float kLeast = .05f, kCut = 12;

    static double Seconds(std::int64_t ns) { return static_cast<double>(ns) * 1e-9; }
    const Moment& newest() const { return past_[(count_ - 1) % past_.size()]; }  // before the first one: an empty one

    // None for a moment before the first heading that is known.
    std::optional<float> HeadingAt(std::int64_t display) const {
        const Moment* after = &newest();
        for (std::size_t back = 0; back < std::min(count_, past_.size()); ++back) {
            const auto& at = past_[(count_ - 1 - back) % past_.size()];
            if (at.display <= display) {
                if (after == &at) return at.heading;
                const auto part = static_cast<float>(static_cast<double>(display - at.display) / static_cast<double>(after->display - at.display));
                return at.heading + std::remainder(after->heading - at.heading, 360.f) * part;
            }
            after = &at;
        }
        return {};
    }

    std::array<Moment, 32> past_{};  // a third of a second at 90 Hz
    std::size_t count_ = 0;
    std::int64_t last_ = 0;
    double delay_ = 0;
};

}  // namespace core
