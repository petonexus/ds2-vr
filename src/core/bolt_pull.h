// The left hand pulls the bolt of a long gun back and lets it go. Read only while the gun waits for it, so the place is
// generous: anywhere along the gun, from behind the right hand to the fore-end, on either side.
#pragma once

#include <cstdint>
#include <optional>

#include "core/grip_sample.h"
#include "core/rumble.h"

namespace core {

class BoltPull {
public:
    // Both hands in the tracking space, on each frame in which the gun waits for its bolt. True once, when the bolt has gone
    // back and the hand has opened or followed it forward again.
    bool Pull(std::uint64_t now, const GripSample& hands, bool grip_active);
    void Reset() { *this = {}; }
    bool TakeBack();  // true once in each pull, when the bolt has come all the way back
    // The spring under the hand: a tap for each centimetre, stronger the farther back, and a click where the bolt stops.
    Tick TakeTick();

private:
    std::optional<std::uint64_t> last_;  // the last sample with both hands in sight
    bool lost_ = false;                  // a hand has been out of sight since
    bool open_ = false, held_ = false, back_ = false;
    float mark_ = 0, furthest_ = 0;  // along the barrel, forward positive: where the pull began and how far back it came
    float along_ = 0;                // where the hand was seen last
    int felt_ = 0;                   // taps of this pull so far
    bool came_back_ = false;
    std::uint64_t since_ = 0;        // when the hand was last at the mark
    std::uint64_t reach_ = 0;        // when the hand closed on its way to the gun
    Vec3 hand_{};
    Tick tick_{};
};

}  // namespace core
