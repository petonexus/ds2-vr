// What the body does under the headset in place of a button: a hop out of bent knees, a quick move to one side behind raised
// forearms, and a lean against a fall. Lengths are metres of the room, times the clock of the display.
//
//   - All of them look at the neck and not at the eyes, so that a turn of the head is no movement.
//   - The headset's loop can run at 30 poses a second, so nothing here asks for more than a few poses in its time.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/arm_jump.h"
#include "core/pose.h"

namespace core {

// The way a head looks along the floor, and the way to its right.
struct FloorAxes {
    Vec3 forward, right;
};
// Nothing for a head that looks almost straight up or down.
inline std::optional<FloorAxes> FloorAxesOf(const Pose& head) {
    auto forward = Rotate(head.orientation, {0, 0, -1});
    forward.y = 0;
    const float length = Length(forward);
    if (!(length > .35f)) return std::nullopt;
    forward = forward * (1.f / length);
    return FloorAxes{forward, Cross(forward, {0, 1, 0})};
}

// The middle of the neck under these eyes, at the height of the eyes.
inline Vec3 NeckUnder(const Pose& head, const FloorAxes& axes) { return head.position - axes.forward * .10f; }

// Where the neck was in the last second.
class NeckPath {
public:
    struct Point {
        std::uint64_t time = 0;
        Vec3 at{};
    };
    void Add(std::uint64_t now, Vec3 at) {
        if (count_) {
            const auto last = points_[(next_ + points_.size() - 1) % points_.size()].time;
            if (now < last || now - last > kGapMs) count_ = 0;  // another clock, or the head was away
            else if (now - last < kStepMs) return;
        }
        points_[next_] = {now, at};
        next_ = (next_ + 1) % points_.size();
        count_ = std::min(count_ + 1, points_.size());
    }
    // Newest first.
    template <class See>
    void Each(See see) const {
        for (std::size_t back = 1; back <= count_; ++back) see(points_[(next_ + points_.size() - back) % points_.size()]);
    }

private:
    static constexpr std::uint64_t kStepMs = 8, kGapMs = 250;
    std::array<Point, 128> points_{};
    std::size_t next_ = 0, count_ = 0;
};

// A jump without a run: the player comes up out of bent knees and throws both arms up, as for the jump out of a run
// (core/arm_jump.h). Somebody who only gets up does not jump.
//
//   - Hands thrown as far as 20 cm over the eyes are a jump with straight knees too. His third try with a gun out was one, 31 cm over
//     them (session S007, voice 2474 s). In that session and the one before nothing but his jumps brought both hands there
//     from the belt in a third of a second. Hands on their way to the headset stay under 8 cm.
//   - A small dip has to be seen on its way down and up. He also goes down by 25 to 50 cm and stays there for a second or two
//     before he jumps (session S017, voice 2142 s to 2152 s), so a quick rise by more than a dip is enough.
//   - That deep the game has crouched the player, and it does not jump from there. The mod lets the crouch go as soon as the
//     head is up (core/head_down.h), and the game says so 0.2 to 0.4 s after the arms are up. The jump waits for that word.
class KneeHop {
public:
    static constexpr std::uint64_t kDipMs = 900, kRiseMs = 400, kWaitMs = 900;
    static constexpr float kLeast = .06f, kRisen = .12f;
    static constexpr float kHigh = .20f;  // metres over the eyes

    // Once per frame, after the path has this frame's neck. `crouched` is what the game says. With an `edge` before a hand both of
    // them go up to take it, so only bent knees jump there. True while the jump's button is to be held.
    bool Follow(std::uint64_t now, const std::optional<Vec3>& head, const NeckPath& path,
                const std::array<std::optional<Vec3>, 2>& hands, bool free, bool crouched = false, bool edge = false) {
        if (now < last_) *this = {};
        last_ = now;
        const bool high = !edge && head && hands[0] && hands[1] && std::min(hands[0]->y, hands[1]->y) - head->y >= kHigh;
        const bool throws = arms_.Follow(now, head, hands, free && head && Rises(now, head->y, path), free, high);
        if (throws && !throws_) thrown_ = now, pressed_.reset();
        throws_ = throws;
        if (!thrown_) return false;
        if (!pressed_) {
            if (!free || now - *thrown_ > kWaitMs) thrown_.reset();
            if (!thrown_ || crouched) return false;
            pressed_ = now;
        }
        return now - *pressed_ < ArmJump::kPulseMs;
    }
    // From the throw to the landing, the wait for the game included.
    bool InAir(std::uint64_t now) const {
        return thrown_ && now >= *thrown_ && (pressed_ ? now - std::min(now, *pressed_) < ArmJump::kAirMs : now - *thrown_ <= kWaitMs);
    }

private:
    static bool Rises(std::uint64_t now, float height, const NeckPath& path) {
        std::optional<NeckPath::Point> low;
        path.Each([&](const NeckPath::Point& point) {
            if (now - point.time <= kRiseMs && (!low || point.at.y < low->at.y)) low = point;
        });
        if (!low) return false;
        float before = low->at.y;
        path.Each([&](const NeckPath::Point& point) {
            if (now - point.time <= kDipMs && point.time <= low->time) before = std::max(before, point.at.y);
        });
        const float risen = height - low->at.y;
        return risen >= kRisen || (before - low->at.y >= kLeast && risen >= kLeast);
    }
    ArmJump arms_;
    std::optional<std::uint64_t> thrown_, pressed_;
    std::uint64_t last_ = 0;
    bool throws_ = false;
};

// The dodge: with both fists up as a block, the head goes to one side at once. The game takes its jump button and the stick
// for it while it guards. One move is one dodge, and the way back is none.
//
//   - He showed it in session S017 (voice 1863 s to 1865 s, and 1483 s in the fight): 9 to 19 cm in a third of a
//     second. With the fists up his sway stayed at 8 cm or less in that time.
//   - A blow takes the body to one side by as much, and back. So only what the head goes with the fists up counts.
//   - From one side he went on to the other within 0.8 s. That is a dodge once the head is as far past where the first began.
class SideStep {
public:
    static constexpr std::uint64_t kWindowMs = 360, kGuardMs = 150, kAgainMs = 1200, kRestMs = 500;
    static constexpr std::uint64_t kLeadMs = 40, kPressMs = 120, kStickMs = 220;  // the stick is there before the button and after it
    static constexpr float kFar = .09f, kStraight = .7f;  // how far in the window, and how much of it may go ahead or back

    // Once per frame, after the path has this frame's neck.
    void Follow(std::uint64_t now, const NeckPath& path, const std::optional<FloorAxes>& axes, bool guards) {
        if (stepped_ && now < *stepped_) stepped_.reset();
        if (!guards || !axes) {
            since_.reset();
            return;
        }
        if (!since_ || now < *since_) since_ = now;
        if (now - *since_ < kGuardMs || (stepped_ && now - *stepped_ < kRestMs)) return;
        std::optional<Vec3> at, from;
        float most = 0;
        path.Each([&](const NeckPath::Point& point) {
            if (now - point.time > kWindowMs || point.time < *since_) return;
            if (!at) at = point.at;
            const auto way = *at - point.at;
            const float side = Dot(way, axes->right), ahead = Dot(way, axes->forward);
            if (std::abs(ahead) <= kStraight * std::abs(side) && std::abs(side) > std::abs(most)) most = side, from = point.at;
        });
        if (std::abs(most) < kFar) return;
        const bool goes_on = stepped_ && now - *stepped_ < kAgainMs;
        if (goes_on && ((most > 0) == right_ || Dot(*at - from_, axes->right) * (most > 0 ? 1.f : -1.f) < kFar)) return;
        stepped_ = now;
        if (!goes_on) from_ = *from;
        right_ = most > 0;
    }
    // Which way the stick is to be pushed now: -1 to the left, 1 to the right.
    std::optional<int> Stick(std::uint64_t now) const {
        if (!stepped_ || now < *stepped_ || now - *stepped_ >= kStickMs) return std::nullopt;
        return right_ ? 1 : -1;
    }
    bool Presses(std::uint64_t now) const {
        return stepped_ && now >= *stepped_ + kLeadMs && now < *stepped_ + kLeadMs + kPressMs;
    }

private:
    std::optional<std::uint64_t> since_, stepped_;
    Vec3 from_{};  // where the first of them began
    bool right_ = false;
};

// The game says which strap would keep the player on his feet. A body that leans to that side pulls it. What counts is the way
// from where the neck was before the game asked, so somebody who always stands a little askew leans no more than others.
class BalanceLean {
public:
    static constexpr float kTakes = .07f, kLets = .04f;
    static constexpr std::uint64_t kLingerMs = 400;  // the game stops asking as soon as the pull begins to help

    // Once per frame. `asked` is the strap that the game wants, 0 left and 1 right. Gives the strap to pull.
    std::optional<std::size_t> Follow(std::uint64_t now, const std::optional<Vec3>& neck, const std::optional<FloorAxes>& axes,
                                      const std::optional<std::size_t>& asked) {
        if (now < last_ || now - last_ > 500 || !neck || !axes) {
            *this = {};
            last_ = now;
            return std::nullopt;
        }
        const float passed = static_cast<float>(now - last_);
        last_ = now;
        if (asked) {
            if (asked_ != asked) leans_ = false;
            asked_ = asked;
            asked_at_ = now;
        } else if (asked_ && now - asked_at_ > kLingerMs) {
            asked_.reset();
            leans_ = false;
        }
        if (!rest_) rest_ = *neck;
        if (!asked_) {
            rest_ = *rest_ + (*neck - *rest_) * std::min(1.f, passed / 1000.f);
            return std::nullopt;
        }
        const float lean = Dot(*neck - *rest_, axes->right) * (*asked_ ? 1.f : -1.f);
        leans_ = lean > (leans_ ? kLets : kTakes);
        return leans_ ? asked_ : std::nullopt;
    }

private:
    std::optional<Vec3> rest_;
    std::optional<std::size_t> asked_;
    std::uint64_t last_ = 0, asked_at_ = 0;
    bool leans_ = false;
};

}  // namespace core
