// Both sticks clicked and held are the game's Start, held, as to take a vehicle apart: the headset's own menu button cannot be
// held for that, because Virtual Desktop and the mod's panel take it.
//
//   - Neither click leaks, no stick moves the player while both are down, and what is still held afterwards does nothing until
//     it is let go. The button comes `kStartMs` after the second click, so both sticks pressed by accident open no menu.
//   - A single click waits at most `kWaitMs` for the other one, and only with both controllers there and both sticks at rest:
//     his two clicks were 36 ms apart (headset run S017, 46:20.1), and all 30 clicks of his runs came with that stick
//     past 0.47 of its travel. One that is over before that is given on in full.
//   - The press itself takes first person away, for the menu that it may open. The hold outlives that: on 2026-12-22 (run
//     S029, 45:25.6) it ended after a tenth of a second, which is the tap that opens the menu.
//   - Beside a vehicle that may come apart the camera stays instead, for the three seconds that the game counts. On 2026-12-23
//     (run S030, 38:50) the picture went flat after a third of a second, and he let go after one.
//     When he lets go too soon the button stays down for `kGiveBackMs` more while the camera goes back. The game makes a tap of
//     such a hold, and its terminal then opens on the flat page as for any other Start. Near the end of the count
//     (`kNearlyGone`) that would finish it, so there it is only the moment that asks for the camera (`kAskBackMs`).
//   - Beside one that the game does not let go, with cargo on it, the button never comes: it could only open the menu.
#pragma once

#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

#include "core/pad_lease.h"
#include "core/rumble.h"

namespace core {

// What the game makes of a held Start here: a menu, or a parked vehicle comes apart, or would but for its cargo.
enum class HoldOffer : std::uint8_t { None, Open, Refused };

// The count of that hold in both hands: a pulse as it begins and one at each half second of the game's own three, stronger from one
// to the next, and a long one as the vehicle goes. Two hard ones say that the game refuses.
class HoldPulse {
public:
    static constexpr int kSteps = 6;
    // Once per frame. `share`: how much of it the game has counted, or nothing once it offers it no more.
    Tick Follow(bool held, HoldOffer offer, std::optional<float> share) {
        if (!held || offer == HoldOffer::None) return *this = {}, Tick{};
        if (offer == HoldOffer::Refused) return std::exchange(over_, true) ? Tick{} : Tick{.8f, 70, 160};
        if (over_) return {};
        if (share ? *share >= .999f : last_ >= .9f) return over_ = true, Tick{.9f, 160};
        if (!share) return {};
        last_ = *share;
        const int step = static_cast<int>(*share * kSteps);
        if (step <= step_) return {};
        step_ = step;
        return {.3f + .08f * static_cast<float>(step), 35};
    }

private:
    int step_ = -1;
    float last_ = 0;
    bool over_ = false;
};

class StickChord {
public:
    static constexpr std::uint64_t kWaitMs = 80, kPairMs = 250, kStartMs = 200, kLeastMs = 80, kGiveBackMs = 300, kAskBackMs = 50;
    static constexpr float kMoves = .4f, kRest = .3f, kNearlyGone = .85f;

    // Once per frame, before anything reads the buttons or the sticks. `world` is whether they have the world's meanings, and
    // `bound` the clicks (kPadLeftStick, kPadRightStick) whose controllers are there. One that comes back held is no click.
    // `no_menu` is `world` without first person: a Start that is down stays down while it holds. `offer` counts as the button
    // would come, and for the whole of that hold. `share` is how much of it the game has counted, while the vehicle is there.
    void Follow(bool world, std::uint16_t bound, PadSample& pad, bool no_menu = false, HoldOffer offer = HoldOffer::None,
                std::optional<float> share = {}) {
        constexpr std::uint16_t both = kPadLeftStick | kPadRightStick;
        const auto now = pad.time;
        const auto held = static_cast<std::uint16_t>(pad.keys.buttons & both);
        eaten_ = static_cast<std::uint16_t>((eaten_ | (bound & ~std::exchange(bound_, bound))) & held);
        auto free = static_cast<std::uint16_t>(held & ~eaten_);
        pad.keys.buttons &= static_cast<std::uint16_t>(~both);
        const bool back = last_ && now < *last_;
        if (both_since_ && held != both && purpose_ == HoldOffer::Open && share && !back)
            give_back_ = now + (*share < kNearlyGone ? kGiveBackMs : kAskBackMs), purpose_.reset();
        if (back || !(world || no_menu)) give_back_ = 0;
        const bool gives_back = now < give_back_;
        if (!world && no_menu && !back && both_since_ && now - *both_since_ >= kStartMs && held == both) {
            last_ = now;
            pad.sticks = {};
            Press(pad, offer);
            return;
        }
        if (!world || back) {
            if (both_since_ || first_) eaten_ = held;  // begun in the world: no menu gets the rest of it
            both_since_.reset(), first_.reset();
            still_ = in_world_ = false, replay_ = 0;
            last_ = now;
            pad.keys.buttons |= static_cast<std::uint16_t>(held & ~eaten_);
            if (gives_back) pad.keys.buttons |= kPadStart, pad.sticks = {};
            return;
        }
        last_ = now;
        if (!std::exchange(in_world_, true)) {
            eaten_ = held;  // nor does the world get what a menu was given
            free = 0;
        }
        if (both_since_ && held != both) {
            both_since_.reset();
            eaten_ = held;
            still_ = true;
        }
        if (gives_back) {
            eaten_ = held;
            pad.sticks = {};
            pad.keys.buttons |= kPadStart;
            return;
        }
        if (!both_since_ && free == both && first_ && now - *first_ <= kPairMs && Travel(pad.sticks.left) < kMoves) {
            both_since_ = now;
            purpose_.reset();
            first_.reset();
            replay_ = 0;
        }
        if (both_since_) {
            pad.sticks = {};
            if (now - *both_since_ >= kStartMs) Press(pad, offer);
            return;
        }
        if (still_) {
            if (Travel(pad.sticks.left) > kRest || Travel(pad.sticks.right) > kRest) pad.sticks = {};
            else still_ = false;
        }
        if (held && eaten_) return;
        if (free) {
            if (!first_) {
                first_ = now;
                button_ = free;
                waits_ = bound == both && Rests(pad);
            }
            if (waits_ && now - *first_ < kWaitMs && Rests(pad)) return;
            waits_ = false;
            pad.keys.buttons |= free;
            return;
        }
        if (first_ && waits_) replay_ = now + kLeastMs;  // a click that was over while it waited
        first_.reset();
        waits_ = false;
        if (now < replay_) pad.keys.buttons |= button_;
    }
    bool held() const { return both_since_.has_value(); }
    // What the hold is for, from the moment in which its button comes.
    HoldOffer purpose() const { return both_since_ && purpose_ ? *purpose_ : HoldOffer::None; }

private:
    void Press(PadSample& pad, HoldOffer offer) {
        if (!purpose_) purpose_ = offer;
        if (*purpose_ != HoldOffer::Refused) pad.keys.buttons |= kPadStart;
        if (*purpose_ == HoldOffer::Open) pad.keys.buttons |= kPadKeepsView;
    }
    static float Travel(const PadStick& stick) { return std::hypot(stick.x / 32767.f, stick.y / 32767.f); }
    static bool Rests(const PadSample& pad) { return Travel(pad.sticks.left) < kMoves && Travel(pad.sticks.right) < kMoves; }
    std::optional<std::uint64_t> last_, first_, both_since_;  // since when one stick is down, and both
    std::uint16_t bound_ = 0;
    std::uint16_t button_ = 0, eaten_ = 0;                    // the first click, and those that do nothing until let go
    std::uint64_t replay_ = 0, give_back_ = 0;
    std::optional<HoldOffer> purpose_;
    bool waits_ = false, still_ = false, in_world_ = false;
};

}  // namespace core
