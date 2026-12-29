// The aim of a ladder's preview from both hands, as if they held it. Closing both shows it, with no trigger, and letting go lays it. Its
// place is the middle between the hands, and it points along the line from the nearer one to the farther one.
//
//   - Both grips suffice. Requiring the left trigger for the preview made it easy to miss. A tester closed
//     both hands on the ladder seven times in 20 seconds and saw nothing (S014).
//   - The aim has no roll: its right side stays level, as the game's camera, whose place it takes, has it nearly always. The search
//     turns its boxes with the whole frame that it is given (the hook map, under the construction preview), so a roll would not be
//     dropped, and the line between two hands says nothing about one. The tilt is that of the line.
//   - Two hands side by side, as they are to pull the ladder long (core/ladder_length.h), point nowhere: then the right hand aims by
//     itself, as with one hand. So it does with a line that is nearly upright, or hands that are too close to tell a direction.
//   - The second hand has to close while the ladder is out. The right one is often closed since the wheel, where it took the ladder.
//     It counts as closed by then, though the wheel keeps its grip from the game until it opens (xr/gear_wheel.h).
//   - Hands that close at the chest straps hold those, with a ladder in the hand too, and nothing shows until one of them has opened.
//     Their middle was within 9 cm of the eyes, seen from above, and 22 to 30 cm ahead when he meant the ladder (15 sessions).
//   - From the moment that one of them lets go the spot stands still, for a hand that opens moves, and the preview stays up for `kSpotMs`.
//     The second one lays it by then. Whoever wants to keep the ladder opens one hand and leaves the other closed until it is gone. A
//     hand that closes again meanwhile, to pull anew, goes on with it.
//   - The left trigger still holds the preview up for one hand. While it is held, hands that open lay nothing: he goes on with one.
//   - Laid is a press of the trigger that lays it with one hand, and only at a spot that the game accepts.
//
// The left hand alone is enough, by his choice of 26 December 2026. It closes on the ladder that the right one carries, the preview
// shows at once, and it stays on the ladder until it opens. In the evening before he closed it so twice, for .7 and .8 s, and saw
// nothing (S008, 26:02.9 and 26:03.9).
//   - On the ladder is within `kReach` of the right hand, out before the eyes and well below them. In five sessions his left one closed
//     so sixteen times. Of 102 hands that closed on a chest strap 10 did, all with no ladder in the hand. The right one may be open.
//   - The aim is the one above, whatever the right hand does. As that one opens it moves, so the aim stands still for `kStillMs`.
//   - With the right one open, letting go lays the ladder. A tap shorter than `kTapMs` puts the preview back and lays nothing.
//   - With the right one closed the rule for two hands above goes on, and so does his way to keep the ladder.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace core {

class TwoHandAim {
public:
    struct Sample {
        std::uint64_t time;
        Vec3 eyes;
        std::array<std::optional<Vec3>, 2> hands;  // left, right, in the frame of the eyes and of the aim
        std::array<float, 2> grips;                // how far each is closed
        std::optional<Pose> own;                   // what the right hand aims at by itself
        bool trigger;                              // the left one, which holds the preview up for one hand
        bool accepted;                             // the game's last word: it would build where it was told to
        bool left_alone = false;                   // whether the left hand is enough
    };
    static constexpr float kCloses = .6f, kOpens = .4f;     // of a grip, as in core/ladder_length.h
    static constexpr float kApart = .18f, kNear = .12f;     // metres between the hands: to begin, and to go on
    static constexpr float kBefore = .15f;                  // of their middle, level from the eyes, as they close
    static constexpr float kAhead = .643f, kAcross = .423f; // the line against straight ahead: 50 degrees to begin, 65 to go on
    static constexpr float kSteepest = .94f;                // of the line that is height: 70 degrees up or down
    static constexpr float kReach = .5f;                    // metres from the right hand to a left one that closes on the ladder
    static constexpr float kLeftOut = .22f, kLeftDown = .34f;  // of that one from the eyes, level and down. His sixteen: .27 to .40, .38 to .59
    static constexpr std::uint64_t kOtherMs = 400, kSpotMs = 1500, kStillMs = 400, kTapMs = 400;
    static constexpr std::uint64_t kAskMs = 300, kPressMs = 150, kKeepMs = 400;  // as for the hand that strikes down (xr/body_plant.cpp)

    void Cancel() { *this = {}; }  // no ladder in the hand

    // Once per frame while a ladder is in the hand.
    void Follow(const Sample& now) {
        if (now.time < last_) return Cancel();
        last_ = now.time;
        if (!now.hands[0] || !now.hands[1]) return Drop();
        if (laid_) return Lay(now);
        const auto was = closed_;
        for (std::size_t side = 0; side < 2; ++side) closed_[side] = now.grips[side] > (closed_[side] ? kOpens : kCloses);
        const bool both = closed_[0] && closed_[1];
        if (!both || now.trigger) ready_ = true;
        if (!closed_[0]) left_ready_ = true;
        else if (now.left_alone && left_ready_ && !was[0] && !now.trigger && OnLadder(now)) left_ = now.time;
        if (was[1] && !closed_[1]) right_opened_ = now.time;
        if (both || (left_ && closed_[0])) {
            if (!left_ && !aim_ && !now.trigger && !Before(now)) ready_ = false;
            if (!left_ && !ready_) return;
            opened_.reset();
            if (aim_ && !closed_[1] && right_opened_ && now.time - *right_opened_ < kStillMs) return;
            const auto line = Line(now);
            two_ = line.has_value();
            aim_ = line ? line : now.own;
            return;
        }
        const bool tap = left_ && !closed_[1] && now.time - *left_ < kTapMs;
        left_.reset();
        if (tap) return Drop();
        if (!aim_) return;
        // With the trigger held the aim stays its time all the same, for a hand that opens and falls is no stroke (xr/body_plant.cpp).
        if (!opened_) opened_ = now.time;
        if (now.time - *opened_ > (now.trigger ? kOtherMs : kSpotMs)) return Drop();
        if (!closed_[0] && !closed_[1] && !now.trigger) {
            laid_ = now.time;
            Lay(now);
        }
    }

    // What the game is to aim with, and the reason to have the preview up without the trigger. Nothing while one hand aims.
    const std::optional<Pose>& aim() const { return aim_; }
    bool two() const { return aim_ && two_; }  // the direction comes from both hands, and not from the right one
    bool left() const { return aim_ && left_; }  // the left hand is on the ladder
    bool Presses(std::uint64_t now) const { return pressed_ && now - *pressed_ < kPressMs; }
    std::optional<std::uint64_t> pressed() const { return pressed_; }

private:
    // The preview goes, and he keeps the ladder. Hands that were lost take it up again when they are back.
    void Drop() {
        const auto ready = ready_, left = left_ready_;
        const auto last = last_;
        *this = {};
        ready_ = ready;
        left_ready_ = left;
        last_ = last;
    }

    void Lay(const Sample& now) {
        if (pressed_) {
            if (now.time - *pressed_ > kKeepMs) Drop();
            return;
        }
        if (now.accepted) pressed_ = now.time;
        else if (now.time - *laid_ > kAskMs) Drop();  // refused
    }

    static bool Before(const Sample& now) {
        const auto way = (*now.hands[0] + *now.hands[1]) * .5f - now.eyes;
        return std::hypot(way.x, way.z) >= kBefore;
    }

    static bool OnLadder(const Sample& now) {
        const auto way = *now.hands[0] - now.eyes;
        return std::hypot(way.x, way.z) >= kLeftOut && way.y <= -kLeftDown && Length(*now.hands[0] - *now.hands[1]) <= kReach;
    }

    std::optional<Pose> Line(const Sample& now) {
        const auto middle = (*now.hands[0] + *now.hands[1]) * .5f;
        const auto across = *now.hands[1] - *now.hands[0];
        const auto from_eyes = middle - now.eyes;
        const float length = Length(across), level = std::hypot(across.x, across.z), out = std::hypot(from_eyes.x, from_eyes.z);
        if (length < (two_ ? kNear : kApart) || std::abs(across.y) > kSteepest * length || out < .05f) return {};
        const float ahead = (across.x * from_eyes.x + across.z * from_eyes.z) / (level * out);
        if (std::abs(ahead) < (two_ ? kAcross : kAhead)) return {};
        const auto forward = across * ((ahead < 0 ? -1.f : 1.f) / length);
        const Vec3 right = Vec3{-forward.z, 0, forward.x} * (length / level);
        return Pose{FromAxes(right, Cross(right, forward), forward * -1.f), middle};
    }

    std::array<bool, 2> closed_{};
    bool ready_ = false;  // a hand was seen open with the ladder out, or the trigger had the preview up already
    bool left_ready_ = false;  // the left one was seen open with the ladder out
    bool two_ = false;
    std::uint64_t last_ = 0;
    std::optional<Pose> aim_;
    std::optional<std::uint64_t> left_, right_opened_;      // when the left hand closed on the ladder, and when the right one opened
    std::optional<std::uint64_t> opened_, laid_, pressed_;  // the first hand, the second one, and the trigger for them
};

}  // namespace core
