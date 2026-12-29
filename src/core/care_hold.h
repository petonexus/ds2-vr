// Both hands take hold of the pod at its base, low on the belly, and rock it. A moment of holding asks for the game's own care
// action, the way the hands move is the way the stick rocks, and both hands open to end it. Lengths are metres of the room.
//
// The hands have to close in that place, stay there and be still, below the straps (core/strap_pull.h) and between the hips
// (core/hip_draw.h), so a hand that comes down from a strap or closes on its way says nothing. A player who falls, walks or draws a
// gun has his hands back at once.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "core/hand_signs.h"
#include "core/head_moves.h"
#include "core/pose.h"

namespace core {

// What the game says of its care action. It judges the rocking by how far the stick travels in a second: `least` is a good
// rock, `most` is where it becomes too hard. Zero when they could not be read.
struct CareWord {
    bool offered = false, active = false;
    float least = 0, most = 0;
};
CareWord ReadCareWord(std::string_view reply);

// How fast the stick has to go for hands that go at this speed. Hands at rest rock nothing, a gentle rock is well inside what
// the game calls good, and only a shake goes past it.
inline float RockPace(float speed, float least, float most) {
    if (!(least > 0 && most > least && most < 1000)) least = .5f, most = 4;
    constexpr float kRest = .03f, kGentle = .08f, kLively = .90f, kShake = 1.30f;  // metres a second, on average
    const float slow = std::lerp(least, most, .25f), fast = std::lerp(least, most, .75f);
    if (!(speed > kRest)) return 0;
    if (speed < kGentle) return slow * (speed - kRest) / (kGentle - kRest);
    if (speed < kLively) return std::lerp(slow, fast, (speed - kGentle) / (kLively - kGentle));
    return speed < kShake ? fast : most * 1.5f;
}

class CareHold {
public:
    static constexpr std::uint64_t kOpenMs = 100, kHoldMs = 700, kOfferMs = 1200, kMostMs = 3000, kBeginMs = 2500, kLetGoMs = 250,
                                   kLeaveMs = 15000;

    struct Act {
        bool start = false, stop = false;  // the buttons that begin and end the action are to be held
        std::optional<float> stick;        // the left stick, 0 to 1 ahead
        float answer = 0;                  // the pod's own, felt in both hands: 0 to 1, for the frame that ends one good rock
    };

    // Whether to ask the game for its offer now. It makes one only while it is asked.
    bool asks() const { return phase_ == Phase::Holding || phase_ == Phase::Beginning; }
    // Whether to hear what the game says of the action, which needs no offer once it runs. One that was asked for can still begin
    // after the hands have opened.
    bool listens() const { return asks() || active() || asked_at_; }
    // The hands hold the pod, so they pull no strap and no trigger.
    bool holds() const { return phase_ != Phase::Idle && !away_; }
    bool active() const { return phase_ == Phase::Caring; }
    // The hands have let go for longer than the game's own end can take, and the action still runs: it is to be ended without it.
    bool leaves() const { return letting_go_ && last_ && *last_ - open_since_ >= kLeaveMs; }
    // A menu, a vehicle or a ladder: these hands do something else now. An action that still runs after it goes on.
    void Pause() { away_ = true; }

    // Once per frame. `may_begin` is whether the player stands still with nothing else to do with these hands.
    Act Follow(std::uint64_t now, const std::optional<Pose>& head, const std::optional<FloorAxes>& axes, const SignHands& hands,
               const CareWord& word, bool may_begin) {
        if (last_ && now < *last_) *this = {};
        const auto passed = last_ ? now - *last_ : 0;
        const bool gap = std::exchange(away_, false) || passed > kGapMs;
        last_ = now;
        if (axes) seen_ = {*axes, now};
        if (gap && !word.active) Enter(Phase::Idle, now);
        if (word.active && phase_ != Phase::Caring) {
            // One that these hands asked for is theirs, also when they opened before it began. One that somebody else began goes on
            // until these hands have held it.
            const bool ours = asked_at_.has_value();
            Enter(Phase::Caring, now);
            gripped_ = ours;
            asked_at_.reset();
        }
        if (asked_at_ && now - *asked_at_ > kBeginMs) asked_at_.reset();
        switch (phase_) {
        case Phase::Idle:
            if (!may_begin) opened_ = {}, taken_ = {};
            else if (Took(now, head, hands)) {
                Enter(Phase::Holding, now);
                began_ = now;
                for (std::size_t side = 0; side < 2; ++side) still_[side] = place_[side] = hands[side].grip->position;
            }
            break;
        case Phase::Holding: {
            // The hands were there when they closed. From then on only they count: the head goes down as he looks at them.
            const auto away = [&](const std::array<Vec3, 2>& from, float most) {
                return Length(hands[0].grip->position - from[0]) > most || Length(hands[1].grip->position - from[1]) > most;
            };
            if (!may_begin || !hands[0].grip || !hands[1].grip || !Closed(hands) || away(place_, kLeft)) {
                Enter(Phase::Idle, now);
                break;
            }
            if (away(still_, kStill)) {
                for (std::size_t side = 0; side < 2; ++side) still_[side] = hands[side].grip->position;
                since_ = now;
            }
            if (now - since_ >= kHoldMs && word.offered) {
                Enter(Phase::Beginning, now);
                asked_at_ = now;
            }
            // The game has nothing to care for now. The hands are the player's again, as if nothing had been.
            else if (now - since_ >= kHoldMs + kOfferMs || now - began_ >= kMostMs) Enter(Phase::Idle, now);
            break;
        }
        case Phase::Beginning:
            if (!may_begin || now - since_ >= kBeginMs || !Closed(hands)) Enter(Phase::Idle, now);
            break;
        case Phase::Caring:
            if (word.active) heard_ = now;
            else if (!may_begin) Enter(Phase::Idle, now);
            else if (now - heard_ > kLostMs) Enter(Phase::Spent, now);
            break;
        case Phase::Spent:  // hands that go on holding after the action is over hold nothing, until one of them wants something
            if (!may_begin || Opens(hands[0]) || Opens(hands[1])) Enter(Phase::Idle, now);
            break;
        }
        Act act;
        act.start = phase_ == Phase::Beginning && word.offered;
        if (phase_ != Phase::Caring) return act;
        if (Closed(hands)) gripped_ = true, open_since_ = now, letting_go_ = false;
        else if (!letting_go_ && !Open(hands)) open_since_ = now;
        if (gripped_ && now - open_since_ >= kLetGoMs) letting_go_ = true;
        // The game takes the end only after its first moments, so the button is pressed again until it has.
        act.stop = letting_go_ && word.active && (now - open_since_ - kLetGoMs) % kAgainMs < kPressMs;
        act.stick = Rock(passed, hands, word);
        act.answer = Answer(hands);
        return act;
    }

private:
    static constexpr std::uint64_t kLostMs = 500, kPressMs = 120, kAgainMs = 350, kAxesMs = 4000, kGapMs = 300;
    static constexpr float kStill = .06f, kLeft = .14f;
    enum class Phase { Idle, Holding, Beginning, Caring, Spent };

    void Enter(Phase phase, std::uint64_t now) {
        phase_ = phase;
        since_ = heard_ = open_since_ = now;
        opened_ = {};
        taken_ = {};
        letting_go_ = gripped_ = false;
        were_.reset();
        velocity_ = {};
        speed_ = way_ = 0;
        turned_.reset();
        rocks_ = 0;
    }
    static bool Closed(const SignHands& hands) { return hands[0].curl.grip >= .5f && hands[1].curl.grip >= .5f; }
    static bool Opens(const SignHand& hand) { return hand.curl.grip <= .35f; }
    static bool Open(const SignHands& hands) { return Opens(hands[0]) && Opens(hands[1]); }

    // Where the eyes would be if he looked straight ahead: the neck stays where it is, and the eyes go around it.
    static Pose EyesUpright(const Pose& head, const FloorAxes& axes) {
        constexpr float kAhead = .08f, kUp = .075f;  // metres from the pivot of the neck to the eyes
        const auto pivot = head.position - Rotate(head.orientation, {0, kUp, -kAhead});
        return {head.orientation, pivot + axes.forward * kAhead + Vec3{0, kUp, 0}};
    }
    // Both hands at the base of the pod. The player looks down at them, which takes the eyes ahead and, past a point, says
    // nothing of the way he faces: the last way he faced holds then.
    bool There(std::uint64_t now, const std::optional<Pose>& head, const SignHands& hands) const {
        if (!head || !hands[0].grip || !hands[1].grip || !seen_ || now - seen_->time > kAxesMs) return false;
        const auto eyes = EyesUpright(*head, seen_->axes);
        const auto left = PlaceOf(eyes, seen_->axes, hands[0].grip->position, 0);
        const auto right = PlaceOf(eyes, seen_->axes, hands[1].grip->position, 1);
        const auto low = [](const FromEyes& at) {
            return at.up <= -.58f && at.up >= -.92f && at.out >= -.08f && at.out < .19f && at.ahead >= -.02f && at.ahead <= .45f;
        };
        const float apart = left.out + right.out;
        return low(left) && low(right) && std::abs(left.up - right.up) <= .14f && apart >= .03f && apart <= .34f;
    }
    // Each hand came there open and closed there.
    bool Took(std::uint64_t now, const std::optional<Pose>& head, const SignHands& hands) {
        if (!There(now, head, hands) || !hands[0].free || !hands[1].free) {
            opened_ = {};
            taken_ = {};
            return false;
        }
        for (std::size_t side = 0; side < 2; ++side) {
            const float grip = hands[side].curl.grip;
            if (grip <= .35f) {
                if (!opened_[side]) opened_[side] = now;
                taken_[side] = false;
            } else if (grip >= .6f && opened_[side] && now - *opened_[side] >= kOpenMs) {
                taken_[side] = true;
            }
        }
        return taken_[0] && taken_[1];
    }
    // The stick goes to and fro along its whole way, so what the game measures is the pace alone, whatever curve is on the stick.
    float Rock(std::uint64_t passed, const SignHands& hands, const CareWord& word) {
        const float seconds = static_cast<float>(std::min<std::uint64_t>(passed, 100)) / 1000;
        if (!Closed(hands) || !hands[0].grip || !hands[1].grip) {
            were_.reset();
            velocity_ = {};
            speed_ = way_ = 0;
            return 0;
        }
        const std::array now{hands[0].grip->position, hands[1].grip->position};
        if (seconds > 0) {
            if (were_) {
                constexpr float kSmooth = .06f, kAverage = .40f;  // seconds: a hand that trembles, and one way of the rock
                float speed = 0;  // of the two hands by itself, as one goes up while the other goes down in a rock from side to side
                for (std::size_t side = 0; side < 2; ++side) {
                    auto& velocity = velocity_[side];
                    velocity = velocity + ((now[side] - (*were_)[side]) * (1 / seconds) - velocity) * (1 - std::exp(-seconds / kSmooth));
                    speed += Length(velocity) / 2;
                }
                speed_ += (speed - speed_) * (1 - std::exp(-seconds / kAverage));
            }
            were_ = now;
            way_ = std::fmod(way_ + RockPace(speed_, word.least, word.most) * seconds, 2.f);
        }
        return way_ <= 1 ? way_ : 2 - way_;
    }

    // One way of a rock is over where the hands turn back. A good one is answered, softer each time as it calms, and a shake is not.
    float Answer(const SignHands& hands) {
        constexpr float kWay = .04f, kBack = .015f;  // his own go 20 to 35 cm each way, in 0.65 s
        constexpr float kFirst = .30f, kLast = .06f, kCalms = 7;  // the seventh is felt a third as much as the first, a good while later the last bit
        if (!Closed(hands) || !hands[0].grip || !hands[1].grip) {
            turned_.reset();
            return 0;
        }
        const auto at = hands[0].grip->position;  // one of them says it for both, also in a rock from side to side
        if (!turned_) turned_ = {at, at};
        auto& [from, farthest] = *turned_;
        if (Length(at - from) > Length(farthest - from)) farthest = at;
        if (Length(at - farthest) < kBack) return 0;
        const bool went = Length(farthest - from) >= kWay;  // the first way of a small rock begins in the middle of it, and is half of one
        turned_ = {farthest, at};
        if (!went || !(speed_ > .04f && speed_ < 1.1f)) return 0;  // on average, which is least as they turn
        return kLast + (kFirst - kLast) * std::exp(-static_cast<float>(rocks_++) / kCalms);
    }

    struct Seen {
        FloorAxes axes;
        std::uint64_t time;
    };
    Phase phase_ = Phase::Idle;
    std::optional<std::uint64_t> last_, asked_at_;  // asked: when the button for the beginning was first pressed
    std::uint64_t since_ = 0, began_ = 0, heard_ = 0, open_since_ = 0;
    std::optional<Seen> seen_;
    std::array<std::optional<std::uint64_t>, 2> opened_{};
    std::array<bool, 2> taken_{};
    std::array<Vec3, 2> still_{}, place_{};  // since when they are still, and where they closed
    bool gripped_ = false, letting_go_ = false, away_ = false;
    std::optional<std::array<Vec3, 2>> were_;
    std::array<Vec3, 2> velocity_{};
    float speed_ = 0, way_ = 0;
    std::optional<std::pair<Vec3, Vec3>> turned_;  // where the left hand turned back last, and the farthest it has been since
    unsigned rocks_ = 0;                           // good ones, in this action
};

}  // namespace core
