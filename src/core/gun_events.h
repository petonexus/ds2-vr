// A short history of controller transitions or the player's projectiles, in the same millisecond clock.
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "core/json.h"

namespace core {

namespace gun {
inline constexpr unsigned kLeftTrigger = 1, kRightTrigger = 2, kLeftGrip = 4, kRightGrip = 8;
inline constexpr unsigned kSight = 16, kAimRequest = 32, kFireRequest = 64, kReloadRequest = 128;
inline constexpr unsigned kFocused = 256, kHead = 512, kPanel = 1024, kFirearm = 2048, kTracked = 4096;
}  // namespace gun

class GunEvents {
public:
    static constexpr unsigned kCapacity = 64;
    std::uint64_t count() const { return count_; }
    bool Changed(unsigned value) const { return !count_ || recent_[(count_ - 1) % kCapacity].value != value; }
    void Push(std::uint64_t tick, unsigned value) {
        recent_[count_ % kCapacity] = {tick, value};
        ++count_;
    }

    // The first retained event is number count - length + 1, including repeated ticks.
    // Only the diagnostic reader serializes a snapshot, never the bullet or XR thread.
    std::string Text() const {
        std::string entries = "[";
        const auto first = count_ > kCapacity ? count_ - kCapacity : 0;
        for (auto i = first; i < count_; ++i) {
            const auto& event = recent_[i % kCapacity];
            if (i != first) entries += ',';
            entries += "[" + std::to_string(event.tick) + "," + std::to_string(event.value) + "]";
        }
        return Json().Add("count", count_).Raw("recent", entries + "]").Text();
    }

private:
    struct Event {
        std::uint64_t tick;
        unsigned value;
    };
    std::array<Event, kCapacity> recent_{};
    std::uint64_t count_ = 0;
};

}  // namespace core
