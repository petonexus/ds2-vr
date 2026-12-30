// Hands that go to a place and close or open there, in place of a button: out to what the game offers to use, back to the hip
// with the gun, and off the shoulders with both straps.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

#include "core/hand_signs.h"
#include "core/strap_pull.h"
#include "core/world_buttons.h"

namespace core {

// What the game's button for using something would do now. It knows what is in front of the player; the hand only says yes.
enum class UseOffer { None, Tap, Hold };

// An open hand stretched out in front closes. The place of the door or the terminal is not known here, so without an offer that
// stood before the hand closed this never presses anything. A blow closes the trigger with the grip, or is fast, and a guard
// closes the other hand as well: his 27 closings of an outstretched hand in run S017 were at most 0.8 m/s, with the
// trigger and the other hand open.
class ReachUse {
public:
    // A short grip is a tap of the button, and a hand that stays closed keeps it down where the game counts a hold. Where the game
    // takes a tap, it takes it as the button comes up and only within 0.22 s ("How the pad takes a press" in the hook map). Kept down
    // longer it would use nothing there, so a hand that stays closed on such a prompt lets the button go after `kPressMs` all the same.
    static constexpr std::uint64_t kOfferedMs = 150, kOpenMs = 100, kPressMs = 120, kLongestMs = 6000;
    // The game rewrites its records, so a look at a standing offer misses now and then, and the mod wants two good ones after it.
    // This outlasts two misses with one good look between them: five looks of 44 ms, and a picture.
    static constexpr std::uint64_t kGapMs = 240;
    static constexpr float kCalm = 1.2f, kOpenFinger = .3f, kOpenHand = .35f;  // metres a second from the head, and of a curl
    static constexpr std::uint64_t kSettleMs = 120;  // the mod looks for cargo beside a hand every 100 ms, and the word takes a picture

    // Once per frame. True while the button is to be held: for a moment, or as long as the hand stays closed if the game asks
    // for that.
    bool Follow(std::uint64_t now, const std::optional<Pose>& head, const std::optional<FloorAxes>& axes, const SignHands& hands,
                UseOffer offer, bool allowed, std::uint64_t truck = 0) {
        if (taken_ && now >= *taken_) {
            // The mod shows no offer while the button is down, so only the hand ends a hold, or its longest time.
            const bool held = hold_ && hands[side_].curl.grip >= .4f && now - *taken_ <= kLongestMs;
            if (held || now - *taken_ < kPressMs) return true;
            *this = {};
            return false;
        }
        if (!allowed || !head || !axes || taken_) {
            *this = {};
            return false;
        }
        // The same truck must still be on offer when X goes down. Bridge brief missed reads
        // while the game rebuilds its pad, but never transfer the closing to a different target.
        if (truck_ && (now < seen_ || now - seen_ > kGapMs)) *this = {};
        if (offer != UseOffer::None && truck_ != truck) *this = {};
        if (closed_) {  // on what? Cargo beside the hand, or in it, takes `allowed` away meanwhile
            if (now < *closed_ || !hands[side_].grip || !hands[side_].free || !Takes(hands, side_) || Speed(now, *head, hands, side_) > kCalm)
                *this = {};
            else if (!truck_ || offer == UseOffer::Tap) {
                seen_ = now;
                if (now - *closed_ >= kSettleMs) taken_ = now;
            }
            return taken_.has_value();
        }
        if (offer != UseOffer::None) {
            if (!offered_ || now < *offered_) offered_ = now;
            last_ = offer;
            truck_ = truck;
            seen_ = now;
        } else if (offered_ && (now < seen_ || now - seen_ > kGapMs)) offered_.reset();
        for (std::size_t side = 0; side < 2; ++side) {
            const auto& hand = hands[side];
            const float speed = Speed(now, *head, hands, side);
            if (!hand.grip || !hand.free || !Out(PlaceOf(*head, *axes, hand.grip->position, side), offered_ && truck_)) {
                open_[side].reset();
                continue;
            }
            if (hand.curl.grip <= .35f) {
                if (!open_[side] || now < *open_[side]) open_[side] = now;
            } else if (open_[side] && hand.curl.grip >= .7f) {
                const bool ready = now - *open_[side] >= kOpenMs && offered_ && now - *offered_ >= kOfferedMs;
                open_[side].reset();  // one opening is one try
                if (!ready || !Takes(hands, side) || speed > kCalm) continue;
                closed_ = now;
                side_ = side;
                hold_ = last_ == UseOffer::Hold;
                return false;
            }
        }
        return false;
    }

    // Further out than the straps, the mouth and a fist before a blow.
    // A door can be diagonally ahead on either side. Require a long reach on the hand's
    // own side, below eye level and clear of the chest, for this exception.
    static bool Out(const FromEyes& at, bool truck = false) {
        const bool door = truck && at.ahead >= .25f && at.out >= .35f && at.up >= -.50f && at.up <= -.10f;
        return door || (at.ahead >= .35f && at.up >= -.65f && at.up <= .15f);
    }
    bool closing() const { return closed_.has_value(); }  // a hand has closed, and the button waits for a moment

private:

    // The index finger is off the trigger, and the other hand does nothing.
    static bool Takes(const SignHands& hands, std::size_t side) {
        return hands[side].curl.index <= kOpenFinger && hands[1 - side].curl.grip <= kOpenHand && hands[1 - side].curl.index <= kOpenFinger;
    }
    // Of the hand from the head since the frame before.
    float Speed(std::uint64_t now, const Pose& head, const SignHands& hands, std::size_t side) {
        auto& last = last_at_[side];
        const auto at = hands[side].grip ? std::optional(hands[side].grip->position - head.position) : std::nullopt;
        if (!at) last.reset();
        if (!at) return 0;
        if (last && now == last->first) return speed_[side];
        speed_[side] = last && now > last->first ? Length(*at - last->second) * 1000 / static_cast<float>(now - last->first) : 0.f;
        last = {now, *at};
        return speed_[side];
    }

    std::array<std::optional<std::pair<std::uint64_t, Vec3>>, 2> last_at_{};
    std::array<float, 2> speed_{};
    std::array<std::optional<std::uint64_t>, 2> open_{};
    std::optional<std::uint64_t> offered_, closed_, taken_;
    UseOffer last_ = UseOffer::None;
    std::uint64_t seen_ = 0, truck_ = 0;
    std::size_t side_ = 0;
    bool hold_ = false;
};

// The gun goes back where core/hip_draw.h takes it: the hand that carries it comes to the right hip and closes once. The player
// carries a gun with an open hand, so an arm that only hangs there does nothing. In session S017 he closed the hand
// there once in twelve minutes with a gun, to put it away (voice 832.8 s), and it stood still.
//
//   - The hand has to be open at the hip first. The one that has just drawn a gun there is closed.
//   - A hand that closes on its way up means to aim, so it has to stay where it is for a moment.
class HipReturn {
public:
    static constexpr std::uint64_t kStayMs = 100, kAwayMs = 2500;

    // Once per frame. `gun` is whether a gun is out and does nothing else. True while the button is to be held.
    bool Follow(std::uint64_t now, const std::optional<Pose>& head, const std::optional<FloorAxes>& axes, const SignHand& hand,
                bool gun, bool allowed) {
        if (!allowed || (put_ && now < *put_)) {
            *this = {};
            return false;
        }
        if (hand.curl.grip <= .35f) closed_ = false;
        const auto at = gun && head && axes && hand.grip ? std::optional(PlaceOf(*head, *axes, hand.grip->position, 1)) : std::nullopt;
        if (!at || !AtHip(*at) || !(hand.curl.index < .1f) || (since_ && now < *since_)) open_ = false, since_.reset();
        else if (hand.curl.grip <= .35f) open_ = true, since_.reset();
        else if (hand.curl.grip >= .6f) {
            if (open_) since_ = now, from_ = *at;
            open_ = false;
            if (since_ && (std::abs(at->up - from_.up) > kStill || std::abs(at->out - from_.out) > kStill || std::abs(at->ahead - from_.ahead) > kStill))
                since_.reset();
            if (since_ && now - *since_ >= kStayMs) {
                since_.reset();
                put_ = now;
                closed_ = true;
            }
        }
        return put_ && now - *put_ < kPulseMs;
    }
    // The gun is on its way back, or has just gone. The hand may want it again at once.
    bool Away(std::uint64_t now) const { return put_ && now >= *put_ && now - *put_ < kAwayMs; }
    // This squeeze is for the hip, so it aims nothing.
    bool Squeezes(std::uint64_t now) const { return since_ || (Away(now) && (closed_ || now - *put_ < 600)); }

private:
    static constexpr float kStill = .05f;
    static bool AtHip(const FromEyes& at) {  // the zone of HipDraw
        return at.up >= -.92f && at.up <= -.52f && at.out >= .16f && at.out <= .43f && at.ahead >= -.14f && at.ahead <= .13f;
    }
    std::optional<std::uint64_t> since_, put_;
    FromEyes from_{};
    bool open_ = false, closed_ = false;
};

// The backpack comes off by both straps: both hands close on them, open both arms to the sides, level or downwards, or pull them
// far down, and keep them there for a moment. Straps that are only held, or pulled by a hand's breadth as for the balance, stay.
// The game takes the backpack off after its button has been held for a while, so this holds it until the game says that it is off.
//
//   - His seven tries in session S017 (voice 2199 s to 2255 s): the arms opened by 37 to 64 cm each, or went 41 to 47 cm
//     down. For the balance he pulled 15 to 18 cm (1078 s, 1165 s).
//   - A fist has its trigger closed too, and holds no strap.
class PackPull {
public:
    static constexpr std::uint64_t kPullMs = 1500, kKeepMs = 100, kSlowMs = 400, kLongestMs = 2600, kOffMs = 100;

    // Once per frame. `backpack` is whether the game has it on. True while the button is to be held.
    bool Follow(std::uint64_t now, const std::optional<Pose>& head, const std::optional<FloorAxes>& axes, const SignHands& hands,
                bool backpack, bool allowed) {
        if (!allowed || (taking_ && now < *taking_)) {
            *this = {};
            return false;
        }
        if (taking_) {
            if (backpack) on_at_ = now;
            if (now - *taking_ >= kLongestMs || now - on_at_ >= kOffMs) taking_.reset();
            return taking_.has_value();
        }
        if (!backpack || !head || !axes || !Holds(hands[0]) || !Holds(hands[1])) {
            caught_.reset();
            kept_.reset();
            missed_ = Holds(hands[0]) && Holds(hands[1]);
            return false;
        }
        const std::array at{PlaceOf(*head, *axes, hands[0].grip->position, 0), PlaceOf(*head, *axes, hands[1].grip->position, 1)};
        const bool straps = OnStrap(at[0]) && OnStrap(at[1]);
        if (!caught_ && (missed_ || !straps)) {
            missed_ = true;  // hands that closed elsewhere hold no strap, wherever they go
            return false;
        }
        if (!caught_ || (straps && Near(at[0], caught_->at[0]) && Near(at[1], caught_->at[1]))) {
            if (!caught_) caught_ = Caught{now, at};
            caught_->time = now;  // they rest, so the pull has not begun
            return false;
        }
        if (straps && now - caught_->time > kSlowMs) caught_ = Caught{now, at};  // that is no pull, only a hold that shifts
        if (now < caught_->time || now - caught_->time > kPullMs) {
            caught_.reset();
            kept_.reset();
            missed_ = true;
            return false;
        }
        bool pulled = true;
        for (std::size_t side = 0; side < 2; ++side) {
            const auto& from = caught_->at[side];
            pulled = pulled && (at[side].out - from.out >= kOut || from.up - at[side].up >= kDown);
        }
        if (!pulled) kept_.reset();
        else if (!kept_) kept_ = now;
        if (!kept_ || now - *kept_ < kKeepMs) return false;
        caught_.reset();
        kept_.reset();
        missed_ = true;
        taking_ = on_at_ = now;
        return true;
    }
    bool taking() const { return taking_.has_value(); }

private:
    static constexpr float kOut = .18f, kDown = .30f;
    static bool Holds(const SignHand& hand) { return hand.grip && hand.curl.grip >= .6f && hand.curl.index < .4f; }
    static bool OnStrap(const FromEyes& at) { return StrapThere(at.up, at.ahead, at.out); }
    static bool Near(const FromEyes& a, const FromEyes& b) {
        return std::abs(a.out - b.out) < .04f && std::abs(a.up - b.up) < .04f && std::abs(a.ahead - b.ahead) < .04f;
    }
    struct Caught {
        std::uint64_t time;
        std::array<FromEyes, 2> at;
    };
    std::optional<Caught> caught_;
    std::optional<std::uint64_t> taking_, kept_;
    std::uint64_t on_at_ = 0;
    bool missed_ = false;
};

}  // namespace core
