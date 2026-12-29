// A ladder or an anchor planted by striking the hand down, as the right trigger plants it. The hand that strikes is the one
// that aims, so from the first quick movement on the game keeps the aim from before it: the spot that it showed and accepted
// while the hand was still. A quick movement that turns out to be no stroke gives the aim back to the hand.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace core {

class PlantStrike {
public:
    struct Sample {
        std::uint64_t time;  // of the pose, in milliseconds
        Vec3 palm, eyes;     // in the room
        Pose aim;            // of the same hand, in the frame that the game takes it in
        bool accepted;       // the game's last word: it would build where this hand points
    };

    // In four recordings the hand that points while a preview is up falls at .56 m/s at most. A hand that falls to the side
    // or swings in a run is quicker, and there no preview is up.
    static constexpr float kStill = .20f, kQuick = .45f, kStrikes = 1.3f;  // metres per second, up or down
    static constexpr float kTravel = .14f, kFromEyes = .12f;               // metres down in the room, and from the eyes
    static constexpr std::uint64_t kSpanMs = 45, kStrokeMs = 400, kHoldMs = 900, kSettleMs = 120;

    void Cancel() { *this = {}; }

    // Once for each new pose while a preview is up and nothing else wants the hand. True once, as the stroke lands.
    bool Follow(const Sample& now) {
        if (count_ && now.time == At(0).time) return false;
        if (count_ && (now.time < At(0).time || now.time - At(0).time > 100)) Cancel();
        const auto* before = Before(now.time);
        const float fall = before ? Fall(*before, now) : 0;
        const auto then = before ? *before : now;
        const bool known = before != nullptr;
        points_[next_] = now;
        next_ = (next_ + 1) % points_.size();
        count_ = std::min(count_ + 1, points_.size());
        if (!known) return false;
        if (landed_) return false;  // the owner plants it and says when it is done

        if (std::abs(fall) < kStill) {
            if (!still_) still_ = now.time;
            if (kept_ && now.time - still_ >= kSettleMs) kept_.reset();
            // The sample from before this span: a stroke that begins now has not moved it yet.
            if (!kept_) steady_ = now.accepted ? std::optional(Steady{now.time, then.aim}) : std::nullopt;
        } else still_ = 0;

        if (!kept_) {
            if (std::abs(fall) < kQuick || !steady_ || now.time - steady_->time > kStrokeMs) return false;
            kept_ = steady_->aim;
            steady_.reset();
            began_ = now.time;
            top_ = Higher(then, now);
            peak_ = 0;
            struck_ = 0;
        }
        if (now.time - began_ > kHoldMs) {
            kept_.reset();
            return false;
        }
        if (now.palm.y >= top_.palm.y) {
            top_ = now;
            peak_ = 0;
            struck_ = 0;
        }
        peak_ = std::max(peak_, fall);
        const auto way = now.palm - top_.palm;
        const float down = -way.y, from_eyes = down + (now.eyes.y - top_.eyes.y);
        if (!struck_ && peak_ >= kStrikes && down >= kTravel && from_eyes >= kFromEyes && std::hypot(way.x, way.z) <= down &&
            now.time - top_.time <= kStrokeMs) struck_ = now.time;
        landed_ = struck_ && (fall <= .5f * peak_ || now.time - struck_ >= 100);
        return landed_;
    }

    // What the game shall go on aiming with. Nothing while the hand aims by itself.
    const std::optional<Pose>& kept() const { return kept_; }

private:
    struct Steady {
        std::uint64_t time;
        Pose aim;
    };
    const Sample& At(std::size_t back) const { return points_[(next_ + points_.size() - 1 - back) % points_.size()]; }
    // The youngest sample that is a whole span old.
    const Sample* Before(std::uint64_t time) const {
        for (std::size_t i = 0; i < count_; ++i)
            if (time - At(i).time >= kSpanMs) return &At(i);
        return nullptr;
    }
    static float Fall(const Sample& a, const Sample& b) {
        return (a.palm.y - b.palm.y) * 1000 / static_cast<float>(b.time - a.time);
    }
    static const Sample& Higher(const Sample& a, const Sample& b) { return a.palm.y > b.palm.y ? a : b; }

    std::array<Sample, 24> points_{};
    std::size_t next_ = 0, count_ = 0;
    std::optional<Steady> steady_;
    std::optional<Pose> kept_;
    Sample top_{};
    std::uint64_t began_ = 0, still_ = 0, struck_ = 0;
    float peak_ = 0;
    bool landed_ = false;
};

}  // namespace core
