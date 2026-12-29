// Hand over hand up a rope: a hand that closes above the other one and comes down a little takes the player up a whole step. Hand
// under hand down it: one that closes below the other and goes up takes him down by one.
// The game climbs at its own pace and only takes a stick, so the stick is held until his own movement has made that step.
// Nothing here can let go of the rope: at rest the game leaves the player hanging where he is.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

#include "core/grip_sample.h"

namespace core {

// Where the game has the player on an attached rope, from its reply to an arms sample.
struct RopeSpot {
    int mode = 0;                 // 0 on a slope, 1 against a wall, 2 hanging, 3 between two of them
    std::array<double, 3> at{};   // metres, the third one up
    float across = 0, ahead = 1;  // the stick that goes where the rope does

    bool Upright() const { return mode == 1 || mode == 2; }
};

class RopeClimb {
public:
    // "It has to go up by the grip alone, not by how far my hand moves, with the hand higher up" (23 December 2026, 32:47 to 33:36).
    // Of the 34 pulls that he made there and up to 34:06, 32 began 19 to 99 cm above the hand that held the rope, and two with the
    // other one open, 14 cm over his eyes and 5 under them. 30 had come down by 10 cm within half a second, and all went 30 to 100 cm
    // in the end. A last one closed level with the other hand and climbs nothing.
    // The way down asks for more, so that a low hand that he only lifts to climb on does not count. It works wherever he looks, with
    // a finger on a trigger and with both hands on the rope: he looks at where he goes, and has to get down.
    static constexpr float kPull = .10f;      // metres down from the highest point since the hand closed
    static constexpr float kPush = .20f;      // or up from the lowest one
    static constexpr float kOver = .08f;      // metres above the hand that holds, or below it for the way down
    static constexpr float kShoulder = .25f;  // or, when none does, no farther than this under the eyes
    static constexpr float kLow = .16f;       // and for the way down at least this far under them
    // Against a wall the game climbs in whole steps of 40 cm and ends one that has begun without the stick (simulator run
    // S028, 004: a pull of 30 cm took two). On a slope and in the air a step is as long.
    static constexpr float kStep = .40f;

    // Every hand has to open before it can pull again.
    void Interrupt() { *this = {}; }

    // Where the stick goes now: 1 up, -1 down and 0 at rest. `hands` are in the room, and `spot` is empty while the game does not say
    // where he is. A repeated game tick is not `fresh`: the hands may have moved, the player has not.
    int Step(std::uint64_t now, const Pose& head, const GripSample& hands, const std::optional<RopeSpot>& spot, bool fresh) {
        const auto passed = now - last_;
        if (!last_ || now < last_ || passed > kGapMs) {
            for (auto& hand : hands_) hand.last.reset();
            Rest();
            seen_ = now;
        }
        last_ = now;
        Pull(passed, head, hands);
        if (fresh && !Follow(now, spot)) return 0;
        // On the ground and on a slope he walks down.
        if (now - seen_ > kUnseenMs || (steps_ < 0 && spot_ && !spot_->Upright())) Rest();
        const int climb = spot_ ? Sign(steps_) : 0;
        if (climb && climb != climbing_) {
            furthest_ = climb * spot_->at[2];
            moving_ = {now, way_};
        }
        return climbing_ = climb;
    }

    // A closed hand that has taken the rope and is in sight.
    bool Holding() const { return std::ranges::any_of(hands_, [](const Hand& hand) { return hand.holds && hand.last; }); }

private:
    static constexpr float kClose = .75f, kOpen = .4f;  // of the grip
    static constexpr int kMostSteps = 2;                // one that he makes and one that waits: an arm is faster than the game
    static constexpr float kWallEnds = .30f, kEnds = .38f;  // of a step, where the stick is no longer needed for the rest of it
    static constexpr float kWrongWay = .10f, kMoving = .01f;
    static constexpr std::uint64_t kGapMs = 250, kUnseenMs = 300, kCoastMs = 400, kStuckMs = 1500;

    struct Hand {
        bool ready = false, holds = false;
        bool pulls = false, pushes = false;  // it closed high enough, or low enough, and has not had its step
        float high = 0, low = 0;             // the highest and the lowest point since then
        std::optional<Vec3> last;            // empty while its place is not known
    };
    struct Moving {
        std::uint64_t time = 0;
        float way = 0;
    };

    static int Sign(int steps) { return (steps > 0) - (steps < 0); }

    void Rest() {
        steps_ = climbing_ = 0;
        gone_ = 0;
    }

    void Ask(int way) {
        if (way != going_) {  // the step that he was in ends by itself, and is none of this one
            steps_ = 0;
            gone_ = 0;
            turned_ = last_;
        } else if (!steps_) gone_ = (std::min)(gone_, 0.f);  // the end of a step that still goes on is not the next one's
        going_ = way;
        steps_ = std::clamp(steps_ + way, -kMostSteps, kMostSteps);
    }

    static bool InReach(const Pose& head, Vec3 hand) {
        auto forward = Rotate(head.orientation, {0, 0, -1});
        // Straight down along the rope the top of his head is what points ahead.
        if (std::abs(forward.y) > .9f) forward = Rotate(head.orientation, {0, forward.y < 0 ? 1.f : -1.f, 0});
        forward.y = 0;
        const auto level = Length(forward);
        if (!(level > .3f && level < 1.01f)) return false;
        const auto offset = hand - head.position;
        const float out = std::hypot(offset.x, offset.z), ahead = Dot(offset, forward) / level;
        // Not an arm that hangs at his side. One that is held out has the rope with his face turned aside too.
        return offset.y > -.65f && offset.y < .65f && out < .85f && ahead > (out > .35f ? -.25f : .1f);
    }

    void Pull(std::uint64_t passed, const Pose& head, const GripSample& hands) {
        for (std::size_t side = 0; side < hands_.size(); ++side) {
            auto& hand = hands_[side];
            const float grip = hands.curls[side].grip;
            const auto& pose = hands.grips[side];
            if (!(grip > kOpen)) {  // also when it is not a number
                hand = {.ready = grip >= 0};
                continue;
            }
            if (!pose || !std::isfinite(Length(pose->position - head.position))) {
                hand.last.reset();
                continue;
            }
            const auto at = pose->position;
            if (hand.holds) {
                // Lost and found somewhere else, or faster than an arm: the rope did not move, so it holds on from here.
                if (!hand.last || Length(at - *hand.last) > .05f + .006f * static_cast<float>(passed)) hand.high = hand.low = at.y;
                hand.high = (std::max)(hand.high, at.y);
                hand.low = (std::min)(hand.low, at.y);
                const bool up = hand.pulls && hand.high - at.y >= kPull, down = hand.pushes && at.y - hand.low >= kPush;
                if (up || down) {
                    hand.pulls = hand.pushes = false;
                    Ask(up ? 1 : -1);
                }
            } else if (hand.ready && grip >= kClose) {
                const auto& other = hands_[1 - side];
                hand.ready = false;
                hand.holds = InReach(head, at);
                const bool under = other.holds && other.last;
                hand.pulls = hand.holds && at.y >= (under ? other.last->y + kOver : head.position.y - kShoulder);
                hand.pushes = hand.holds && at.y <= (under ? other.last->y - kOver : head.position.y - kLow);
                hand.high = hand.low = at.y;
            }
            hand.last = at;
        }
    }

    // False when the player goes the other way instead: the hands let go of the climb, and the game leaves him there.
    bool Follow(std::uint64_t now, const std::optional<RopeSpot>& spot) {
        const auto before = std::exchange(spot_, spot);
        if (!spot) {
            climbing_ = 0;
            return true;
        }
        seen_ = now;
        if (climbing_) pressed_ = now;
        if (!before) return true;
        std::array<double, 3> moved;
        for (std::size_t i = 0; i < moved.size(); ++i) moved[i] = spot->at[i] - before->at[i];
        const auto travel = std::sqrt(moved[0] * moved[0] + moved[1] * moved[1] + moved[2] * moved[2]);
        const double along = going_ * spot->at[2];
        if (climbing_) furthest_ = now - turned_ < kCoastMs ? along : (std::max)(furthest_, along);
        if (!(travel < 1) || (climbing_ && along < furthest_ - kWrongWay)) {
            Interrupt();
            return false;
        }
        if (now - pressed_ > kCoastMs) {  // swinging is not climbing
            gone_ = 0;
            return true;
        }
        auto went = static_cast<float>(spot->Upright() ? going_ * moved[2] : travel);
        if (now - turned_ < kCoastMs) went = (std::max)(went, 0.f);  // the end of a step the other way
        gone_ += went;
        way_ += went;
        if (steps_ && gone_ >= (spot->mode == 1 ? kWallEnds : kEnds)) {
            steps_ -= going_;
            gone_ -= kStep;
        }
        if (way_ - moving_.way > kMoving) moving_ = {now, way_};
        // The top, a ledge or the length of the rope: do not push against it until the next pull.
        if (climbing_ && now - moving_.time > kStuckMs) Rest();
        return true;
    }

    std::array<Hand, 2> hands_{};
    int steps_ = 0;                 // that he still has to make, with the one that he is in: up, or below zero down
    int going_ = 1, climbing_ = 0;  // the way of the last step, and that of the stick now
    float gone_ = 0, way_ = 0;      // metres that he has gone in this step, and in all
    std::optional<RopeSpot> spot_;
    Moving moving_{};
    double furthest_ = 0;  // up, or down as less than nothing, since the game was last asked for it
    std::uint64_t last_ = 0, seen_ = 0, pressed_ = 0, turned_ = 0;
};

}  // namespace core
