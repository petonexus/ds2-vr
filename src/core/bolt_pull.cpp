#include "core/bolt_pull.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace core {
namespace {

constexpr float kClosed = .6f, kOpened = .4f;
constexpr float kBehind = -.16f, kAhead = .48f, kBeside = .24f;  // metres along the barrel from the right palm, and off it
constexpr float kBack = .11f, kReturn = .035f;
constexpr float kTap = .012f;  // of the pull between two taps of the spring
// A hand that only drifts along the gun it supports is no pull.
constexpr std::uint64_t kStrokeMs = 1200, kGapMs = 120;
// The headset loses the hand behind the gun. One that comes back soon, and no farther ahead than its own tremble, went on pulling.
constexpr std::uint64_t kLostMs = 200;
constexpr float kTremble = .01f;
constexpr std::uint64_t kReachMs = 600;  // a hand in a hurry closes before it arrives

}  // namespace

bool BoltPull::TakeBack() { return std::exchange(came_back_, false); }

Tick BoltPull::TakeTick() { return std::exchange(tick_, {}); }

bool BoltPull::Pull(std::uint64_t now, const GripSample& hands, bool grip_active) {
    const auto before = last_;
    // A repeated time is the same sample again. A long loss or a missing grip forgets the stroke, never the open hand's turn: it
    // has to open and close once more.
    if (before && now == *before) return false;
    const auto forget = [&] {
        open_ = held_ = back_ = lost_ = false;
        reach_ = 0;
        felt_ = 0;
        came_back_ = false;
        tick_ = {};
        return false;
    };
    const bool seen = hands.grips[0] && hands.grips[1], late = before && (now < *before || now - *before > (held_ ? kLostMs : kGapMs));
    if (seen) last_ = now;
    if (!grip_active || late || (!seen && !held_)) return forget();
    if (!seen) {
        lost_ = true;
        return false;
    }
    const auto& right = *hands.grips[1];
    const float grip = hands.curls[0].grip;
    const auto off = hands.grips[0]->position - right.position;
    const auto barrel = Rotate(right.orientation, {0, -1, 0});
    const float along = Dot(off, barrel);
    const float beside = Length(off - barrel * along);
    if (!std::isfinite(along + beside + grip)) return forget();
    const float seen_at = std::exchange(along_, along);
    if (held_ && (std::exchange(lost_, false) || now - *before > kGapMs) && along > seen_at + kTremble) return forget();
    const auto step = hands.grips[0]->position - std::exchange(hand_, hands.grips[0]->position);
    if (held_ && Length(step) > .02f + .006f * float(now - *before)) return forget();  // a jump of the tracking is no pull

    if (!held_) {
        if (grip <= kOpened) open_ = true;
        if (grip < kClosed) return false;
        if (std::exchange(open_, false)) reach_ = now;
        if (!reach_ || now - reach_ > kReachMs || along < kBehind || along > kAhead || beside > kBeside) return false;
        held_ = true;
        reach_ = 0;
        back_ = false;
        felt_ = 0;
        mark_ = furthest_ = along;
        since_ = now;
        return false;
    }
    const bool opened = grip < kOpened;
    if (!back_) {
        if (opened) {
            held_ = false;
            open_ = true;
            return false;
        }
        if (beside > kBeside + .10f) return forget();
        // The pull counts from the foremost point of the last moments, so a hand may settle first.
        if (along >= mark_ || now - since_ > kStrokeMs) {
            mark_ = along;
            since_ = now;
            felt_ = 0;
        }
        const float pull = mark_ - along;
        if (pull < kBack) {
            if (const int taps = static_cast<int>(pull / kTap); taps > felt_) {
                felt_ = taps;
                tick_ = {.08f + .42f * pull / kBack, 16};
            }
            return false;
        }
        back_ = came_back_ = true;
        furthest_ = along;
        tick_ = {.85f, 40};
        return false;
    }
    furthest_ = std::min(furthest_, along);
    if (!opened && along - furthest_ < kReturn) return false;
    held_ = back_ = false;
    open_ = opened;
    return true;
}

}  // namespace core
