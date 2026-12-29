// Something holds the player, and the game asks him to press a button over and over. Hands that he shakes press it for him, and so
// does the button itself. Only enable this while the game reports a hold. In
// four samples (76 minutes), normal walking, climbing and interactions produced 167 similar movements.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace core {

class ShakeFree {
public:
    // One way of the hand: at least so far, so fast on the whole of it, and in no more than so long. His own ways in S011
    // (voice 14:39 to 14:43) were 15 to 45 cm long and took 0.3 s.
    static constexpr float kFar = .12f, kFast = .6f, kTurns = .04f;
    static constexpr std::uint64_t kWayMs = 700, kPairMs = 1000, kGapMs = 100;
    static constexpr std::uint64_t kGoesOnMs = 800;                   // the presses after the last way there or back
    static constexpr std::uint64_t kPressMs = 100, kPauseMs = 150;    // the game takes one press for each swing, half a second at least
    static constexpr std::uint64_t kHeldMs = 250;                     // its word may be missing for a frame or two

    // Once per frame. `hands` are in the room, `held` is the game's word and `pressed` whether the button is down for another reason.
    // The answer is whether to hold it down.
    bool Follow(std::uint64_t now, const std::array<std::optional<Vec3>, 2>& hands, bool held, bool pressed) {
        if (held) held_ = now;
        if (!held_ || now < *held_ || now - *held_ > kHeldMs) {
            *this = {};
            return false;
        }
        for (std::size_t side = 0; side < hands.size(); ++side)
            if (!hands[side]) hands_[side] = {};
            else if (hands_[side].ToAndFro(now, *hands[side])) shaken_ = now;
        if (pressed) {  // a new press has to begin with the button up
            down_ = false;
            next_ = now + kPauseMs;
        } else if (down_ && now - since_ >= kPressMs) {
            down_ = false;
            next_ = now + kPauseMs;
        } else if (!down_ && Shakes(now) && now >= next_) {
            down_ = true;
            since_ = now;
        }
        return down_;
    }
    bool Pressing() const { return down_; }
    bool Shakes(std::uint64_t now) const { return shaken_ && now >= *shaken_ && now - *shaken_ <= kGoesOnMs; }

private:
    struct Hand {
        std::optional<Vec3> from;  // where it last turned round
        Vec3 top;                  // the farthest from there
        std::uint64_t from_at = 0, top_at = 0, last = 0, way_at = 0;
        std::optional<Vec3> way;   // the last one that counted, one long
        bool counted = false;

        // Whether this frame completes a way against the one before.
        bool ToAndFro(std::uint64_t now, Vec3 at) {
            if (!from || now < last || now - last > kGapMs) *this = {.from = at, .top = at, .from_at = now, .top_at = now};
            last = now;
            const auto go = at - *from;
            const float gone = Length(go), took = static_cast<float>(now - from_at) / 1000;
            if (gone >= Length(top - *from)) top = at, top_at = now;
            bool pair = false;
            if (!counted && gone >= kFar && gone >= kFast * took && now - from_at <= kWayMs) {
                const auto towards = go * (1 / gone);
                pair = way && Dot(towards, *way) < -.5f && now - way_at <= kPairMs;
                way = towards, way_at = now, counted = true;
            }
            const bool back = Length(at - top) >= kTurns && Length(top - *from) >= kTurns;
            if (back || now - from_at > kWayMs) {
                from = back ? top : at, from_at = back ? top_at : now;
                top = at, top_at = now, counted = false;
            }
            return pair;
        }
    };

    std::array<Hand, 2> hands_{};
    std::optional<std::uint64_t> held_, shaken_;
    std::uint64_t since_ = 0, next_ = 0;
    bool down_ = false;
};

}  // namespace core
