#include "core/frame_heads.h"

#include <algorithm>
#include <cstdlib>

namespace core {

void FrameHeads::Drew(PictureHead head, std::int64_t at) {
    const std::lock_guard lock(lock_);
    frames_[(first_ + count_) % kFrames] = {head, at};
    if (count_ < kFrames) ++count_;
    else first_ = (first_ + 1) % kFrames;
}

PictureHead FrameHeads::Match(std::int64_t at) {
    const std::lock_guard lock(lock_);
    const auto frame = [&](std::size_t i) -> const Frame& { return frames_[(first_ + i) % kFrames]; };
    const auto forget = [&](std::size_t n) {
        first_ = (first_ + n) % kFrames;
        count_ -= n;
    };
    const auto before = count_;
    while (count_ && at - frame(0).at > per_second_ / 4) forget(1);
    std::size_t built = 0;  // frames whose camera came before this picture
    while (built < count_ && frame(built).at < at) ++built;
    if (!built) return {0, before > count_ ? HeadMiss::Expired : HeadMiss::NoCamera};
    // The usual age, once a picture has been placed. Until then the oldest frame is the picture's: the render thread may
    // be a frame ahead, and a frame that is never presented is rare.
    std::size_t pick = 0;
    // With a single candidate there is nothing to rank. Never allocate while holding the presentation lock.
    if (built > 1 && age_count_) {
        auto sorted = ages_;
        std::nth_element(sorted.begin(), sorted.begin() + age_count_ / 2, sorted.begin() + age_count_);
        const auto usual = sorted[age_count_ / 2];
        for (std::size_t i = 1; i < built; ++i) {
            if (std::llabs(at - frame(i).at - usual) < std::llabs(at - frame(pick).at - usual)) pick = i;
        }
    }
    const Frame chosen = frame(pick);
    forget(pick + 1);
    ages_[next_age_] = at - chosen.at;
    if (age_count_ < kAges) ++age_count_;
    next_age_ = (next_age_ + 1) % kAges;
    return chosen.head;
}

}  // namespace core
