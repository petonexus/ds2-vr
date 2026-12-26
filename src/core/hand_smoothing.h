// A One Euro filter (Casiez et al.) on a hand pose, to give what the hand holds some weight: small, slow motion is
// damped, which is the tremor, and fast motion opens the cutoff, so a swing is followed.
#pragma once

#include "core/pose.h"

namespace core {

struct OneEuroParams {
    float min_cutoff_hz;  // lower: steadier when the hand is still
    float beta;           // higher: a fast motion is followed sooner. Hz per unit of speed (m/s; rad/s for rotation)
    float d_cutoff_hz;    // the smoothing of the speed estimate itself
};

struct HandSmoothing {
    OneEuroParams position;
    OneEuroParams rotation;  // filtered more than the position
};

// Presets from the earlier mod, tuned for a held weapon at 60 frames per second. Not yet tuned for this game.
inline constexpr HandSmoothing kLightSmoothing{{2.0f, 10.0f, 4.0f}, {1.5f, 4.0f, 4.0f}};
inline constexpr HandSmoothing kMediumSmoothing{{1.2f, 8.0f, 4.0f}, {0.9f, 3.0f, 4.0f}};
inline constexpr HandSmoothing kHeavySmoothing{{0.7f, 6.0f, 4.0f}, {0.5f, 2.0f, 4.0f}};

// A longer gap between two samples (tracking lost, a pause) starts the filter over.
inline constexpr double kHandSmoothingMaxGapSeconds = 0.2;

// One filter per hand, or per thing that has to be steadied. Call Reset when what it follows changes, for example when
// another item is taken in the hand.
class HandSmoother {
public:
    explicit HandSmoother(const HandSmoothing& settings) : settings_(settings) {}

    void Reset();

    // `seconds` is the sample's time (a display time), growing with each call. Replaces `pose` with the smoothed one and
    // returns true. Returns false and leaves `pose` alone when it is not finite or has no rotation.
    //   - The first sample, and the first after a gap or a long step back, passes unchanged.
    //   - The same time again, or a short step back, gives the last result again.
    bool Step(double seconds, Pose* pose);

private:
    HandSmoothing settings_;
    bool primed_ = false;
    double last_seconds_ = 0.0;
    Pose smoothed_;
    float speed_ = 0.0f;  // the filtered speed of the position, m/s
    float rate_ = 0.0f;   // the filtered turning rate, rad/s
};

}  // namespace core
