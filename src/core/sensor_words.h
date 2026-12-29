// After a scan the game writes over each cargo what it is, its weight, whose it is and how it fares. Its forced first person hides
// those words, so they are given back for a while after every scan, as the hand at the ear does for as long as it stays there.
#pragma once

#include <cstdint>
#include <optional>

namespace core {

class SensorWords {
public:
    static constexpr std::uint64_t kLastsMs = 8000;
    // Metres before the eyes that the interface stands then. It is one flat picture over cargo that lies near and far, so each eye sees
    // the words a little beside what they name: .24 degrees at 3 m and .34 at 60 m. The 8 m of the ear would leave .38 at 3 m.
    static constexpr float kAway = 5;

    // `scans` is the game's own count. Nothing while it cannot be read.
    bool Follow(std::optional<std::int32_t> scans, std::uint64_t now) {
        if (scans) {
            if (scans_ && *scans > *scans_) until_ = now + kLastsMs;
            scans_ = scans;  // a new world counts from one again, and that is no scan
        }
        return now < until_;
    }

private:
    std::optional<std::int32_t> scans_;
    std::uint64_t until_ = 0;
};

}  // namespace core
