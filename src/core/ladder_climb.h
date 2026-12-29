// Hand over hand on a ladder, up and down: a closed hand holds a rung or a rail, and moves the player by as much as it moves.
// The game climbs in steps of its own and only takes a stick, so the way of the hand is a debt that the player's own movement
// along the ladder pays off, and what a step gives too much counts for the next pull.
// Nothing here can let go of the ladder: at rest the game leaves the player where he is.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

#include "core/grip_sample.h"
#include "core/ladder_hold.h"

namespace core {

class LadderClimb {
public:
    // Every hand has to open before it can hold again.
    void Interrupt() { *this = {}; }

    // Where the stick goes now: 1 up, -1 down and 0 at rest. `hands`, `head` and `spot` are in one frame. `spot` is empty while the game
    // does not say where the ladder is. A repeated game tick is not `fresh`: the hands may have moved, the player has not.
    int Step(std::uint64_t now, const GripSample& hands, Vec3 head, const std::optional<LadderSpot>& spot, bool fresh) {
        if (last_ && (now < last_ || now - last_ > kGapMs)) Interrupt();
        const auto passed = last_ ? now - last_ : 0;
        last_ = now;
        if (fresh && spot) See(now, *spot);
        if (!spot_) return 0;
        if (now - seen_ > kUnseenMs) {
            Interrupt();
            last_ = now;
            return 0;
        }
        for (std::size_t side = 0; side < hands_.size(); ++side) Follow(now, passed, side, hands, head);
        // The hand that came last moves him. The other one takes over when it is the one that pulls.
        const auto other = 1 - lead_;
        if (hands_[lead_].hold && hands_[other].hold && std::abs(hands_[other].moved) > .08f && std::abs(hands_[lead_].moved) < .03f) {
            pulled_ += hands_[other].moved;
            Lead(other);
        }
        return pressed_ = Press(now);
    }

    bool Known() const { return spot_.has_value(); }  // where the ladder is
    bool Holding() const { return hands_[0].hold || hands_[1].hold; }
    const std::optional<LadderHold>& hold(std::size_t side) const { return hands_[side].hold; }
    bool TakeClick(std::size_t side) { return std::exchange(hands_[side].click, false); }

    // Says to the mod where to draw the hands that hold the ladder. One that the cameras lose stays there for a moment.
    void Draw(GripSample& drawn) {
        for (std::size_t side = 0; side < hands_.size(); ++side) {
            auto& hand = hands_[side];
            const bool unread = (drawn.paused >> side & 1) != 0;
            if (!hand.hold || (!unread && !(drawn.curls[side].grip > kOpen))) continue;
            if (drawn.grips[side]) {
                hand.drawn = drawn.grips[side];
                hand.curl = drawn.curls[side];
            } else if (hand.drawn) {
                drawn.grips[side] = hand.drawn;
                drawn.curls[side] = hand.curl;
                drawn.paused |= 1u << side;
            }
            if (drawn.grips[side]) drawn.ladder[side] = hand.hold;
        }
    }

private:
    static constexpr float kClose = .75f, kOpen = .4f;  // of the grip
    static constexpr float kAway = .55f;   // metres from a hand to what it holds: the arm is somewhere else
    static constexpr float kStart = .10f;  // near half a step, so that each step is the nearest one
    static constexpr float kMore = .20f;   // and nearly a whole one before the next follows without a rest
    static constexpr float kTurn = .10f;   // the other way: more than a tremor, or a hand that settles
    static constexpr float kMost = .40f, kAhead = .12f;
    static constexpr float kMoving = .01f, kSweep = .10f;  // metres, and metres in a second
    static constexpr std::uint64_t kGapMs = 250, kUnseenMs = 300, kLostMs = 1000, kHandoverMs = 300;
    // The game ramps up from rest. A shorter push does not always make a step (session S021, trial 003).
    static constexpr std::uint64_t kPulseMs = 270;
    // It keeps a direction for 0.12 s unless the stick passes through its middle.
    static constexpr std::uint64_t kNeutralMs = 150, kRestMs = 80;
    static constexpr std::uint64_t kCoastMs = 800, kStuckMs = 1500;

    struct Hand {
        bool ready = false, click = false;
        std::optional<LadderHold> hold;
        std::optional<Vec3> last;  // empty while its place is not known
        Vec3 head;                 // where that was then
        std::uint64_t seen = 0;
        float moved = 0;           // down along the ladder, since the last change of the hand that leads
        std::optional<Pose> drawn;
        HandCurl curl{};
    };

    // What is left of the way of a hand without the part that the head goes with it.
    static float Alone(float hand, float head) {
        return hand > 0 ? hand - std::clamp(head, 0.f, hand) : hand - std::clamp(head, hand, 0.f);
    }

    void Lead(std::size_t side) {
        lead_ = side;
        for (auto& hand : hands_) hand.moved = 0;
    }

    void LetGo(std::size_t side, bool ready) {
        const bool held = hands_[side].hold.has_value();
        hands_[side] = {.ready = ready};
        if (held && lead_ == side && hands_[1 - side].hold) Lead(1 - side);
    }

    void Forgive() {
        pulled_ = climbed_ = furthest_ = 0;
        way_ = 0;
    }

    void See(std::uint64_t now, const LadderSpot& spot) {
        const float moved = spot_ ? spot.body - spot_->body : 0;
        const float seconds = static_cast<float>(now - seen_) / 1000;
        if (!(std::abs(moved) < 1)) {  // another ladder
            Interrupt();
            last_ = now;
        } else {
            if (spot_ && std::abs(moved) > kSweep * seconds) swept_ = now;
            // Only what the stick did, and the step that goes on after it. A step the other way was for an earlier pull.
            if (static_cast<float>(way_) * moved > 0 && (pressed_ || now - stopped_ < kCoastMs)) climbed_ += moved;
        }
        spot_ = spot;
        seen_ = now;
    }

    void Follow(std::uint64_t now, std::uint64_t passed, std::size_t side, const GripSample& hands, Vec3 head) {
        auto& hand = hands_[side];
        const float grip = hands.curls[side].grip;
        const auto& pose = hands.grips[side];
        const bool unread = (hands.paused >> side & 1) != 0;
        if (!unread && !(grip > kOpen)) return LetGo(side, grip >= 0);  // also when it is not a number
        if (unread || !pose || !std::isfinite(Length(pose->position))) {
            hand.last.reset();
            if (hand.hold && now - hand.seen > kLostMs) LetGo(side, false);
            return;
        }
        const auto at = pose->position;
        if (hand.hold) {
            if (Length(at - spot_->At(hand.hold->along, hand.hold->aside)) > kAway) return LetGo(side, false);
            // Lost and found somewhere else, or faster than an arm: the ladder did not move, so it holds on from here.
            if (hand.last && Length(at - *hand.last) <= .05f + .006f * static_cast<float>(passed)) {
                // Bending the knees or stepping back takes the head along. Only an arm pulls.
                const float down = Alone(Dot(*hand.last - at, spot_->up), Dot(hand.head - head, spot_->up));
                hand.moved += down;
                if (lead_ == side) pulled_ += down;
            }
        } else if (hand.ready && grip >= kClose) {
            hand.ready = false;
            hand.hold = TakeLadder(*spot_, *pose, side);
            if (hand.hold) {
                hand.click = true;
                Lead(side);
            }
        }
        hand.seen = now;
        hand.last = at;
        hand.head = head;
    }

    // Which way the hands go, and how much of it the player still has to climb.
    float Owed() {
        if (!way_) {
            if (std::abs(pulled_ - climbed_) < kStart) return 0;
            way_ = pulled_ > climbed_ ? 1 : -1;
            furthest_ = pulled_;
        }
        if (static_cast<float>(way_) * (pulled_ - furthest_) > 0) furthest_ = pulled_;
        else if (std::abs(pulled_ - furthest_) > kTurn) {
            climbed_ = furthest_;
            way_ = -way_;
            furthest_ = pulled_;
        }
        const auto way = static_cast<float>(way_);
        // An arm faster than the game does not leave it climbing long after, and a step longer than the pull takes little from
        // the next one.
        const float owed = std::clamp(way * (pulled_ - climbed_), -kAhead, kMost);
        climbed_ = pulled_ - way * owed;
        return owed;
    }

    int Press(std::uint64_t now) {
        const auto rest = [&] {
            if (pressed_) stopped_ = now;
            return 0;
        };
        if (!Holding()) {
            if (now - held_ > kHandoverMs) Forgive();
            return rest();
        }
        held_ = now;
        const float owed = Owed();
        if (pressed_) {
            if (pressed_ != way_ || (now - started_ >= kPulseMs && owed <= kMore)) return rest();
            if (std::abs(climbed_ - from_) > kMoving) {
                from_ = climbed_;
                moving_ = now;
            }
            if (now - moving_ <= kStuckMs) return pressed_;
            Forgive();  // the end of the ladder, or something in the way: do not push against it until the next pull
            return rest();
        }
        const bool steps = now - swept_ < kRestMs;  // the last one is still on its way
        if (owed < kStart || now - stopped_ < kNeutralMs || (steps && owed <= kMore)) return 0;
        started_ = moving_ = now;
        from_ = climbed_;
        return way_;
    }

    std::array<Hand, 2> hands_{};
    std::size_t lead_ = 0;
    int way_ = 0, pressed_ = 0;
    // Metres up along the ladder that the hands have asked for, that the player has come, and where the hands turned round.
    float pulled_ = 0, climbed_ = 0, furthest_ = 0, from_ = 0;
    std::optional<LadderSpot> spot_;
    std::uint64_t last_ = 0, seen_ = 0, swept_ = 0, held_ = 0, started_ = 0, stopped_ = 0, moving_ = 0;
};

}  // namespace core
