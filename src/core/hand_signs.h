// What a hand says by its shape and place, in place of a button: a thumb up, both hands round the mouth, a finger on the watch.
// Every sign has to be held still or arrived at, so hands that pass by say nothing.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/hand_curl.h"
#include "core/head_moves.h"
#include "core/pose.h"
#include "core/strap_pull.h"
#include "core/wrist.h"

namespace core {

struct SignHand {
    std::optional<Pose> grip;  // in the same space as the head; absent when it or its buttons are not there
    HandCurl curl;
    bool feels_thumb = false;  // the controller says when no thumb is on it
    bool free = false;         // the game says that it holds nothing, and nothing is near to take
};
using SignHands = std::array<SignHand, 2>;  // left, right

// Where a hand is from the eyes: out to its own side, up, and ahead along the floor.
struct FromEyes {
    float out = 0, up = 0, ahead = 0;
};
inline FromEyes PlaceOf(const Pose& head, const FloorAxes& axes, Vec3 at, std::size_t side) {
    const auto offset = at - head.position;
    return {Dot(offset, axes.right) * (side ? 1.f : -1.f), offset.y, Dot(offset, axes.forward)};
}

// A closed hand held out before the player with its thumb up: his sign for a like (his words of 25 December 2026: the Grip closed, the
// thumb off the buttons, the hand upright). The trigger and the other hand may do as they like.
//
// Its limits are from the half minute in which he showed it (run S008, 7:09 to 7:44 of the recording): 0.33 to 0.39 m ahead of
// the eyes, 0.05 to 0.33 below them, upright to 0.95 and more. Before a case he held it nearer, 0.25 to 0.31 m (run S019, 30:40 to
// 30:51), and with 0.30 as the least two of those four times were too near. In the 160 minutes on foot of the 19 recordings before that
// one 0.22 is heard no more often unasked than 0.30, and a like is given only while the game has one on offer. Beside its strap a closing
// hand takes that.
class ThumbUp {
public:
    static constexpr std::uint64_t kHoldMs = 350, kAgainMs = 1000;

    // Once per frame. The hand whose thumb has been up for long enough, once for each time.
    std::optional<std::size_t> Follow(std::uint64_t now, const std::optional<Pose>& head, const std::optional<FloorAxes>& axes,
                                      const SignHands& hands, bool allowed) {
        if (!allowed || !head || !axes || (given_ && now < *given_)) {
            *this = {};
            return {};
        }
        std::optional<std::size_t> by;
        for (std::size_t side = 0; side < 2; ++side) {
            auto& state = sides_[side];
            if (!Up(*head, *axes, hands[side], side)) {
                state = {};
                continue;
            }
            if (!state.up) state.up = now;
            const auto at = hands[side].grip->position;
            if (!state.since || Length(at - state.at) > kStill) {
                state.since = now;
                state.at = at;
            }
            if (state.said || now - *state.since < kHoldMs || (given_ && now - *given_ < kAgainMs)) continue;
            by = side;
        }
        if (!by) return {};
        given_ = now;
        for (auto& state : sides_) state.said = true;  // both thumbs up are one sign
        return by;
    }
    // This hand has its thumb up, so it closes on nothing that the game offers.
    bool shows(std::size_t side) const { return sides_[side].since.has_value(); }
    // Hands to draw with their thumb up, left bit 0 and right bit 1. Not one that only passes through on its way.
    unsigned raised(std::uint64_t now) const {
        unsigned hands = 0;
        for (std::size_t side = 0; side < 2; ++side)
            if (const auto& up = sides_[side].up; up && now >= *up && now - *up >= kDrawnMs) hands |= 1u << side;
        return hands;
    }

private:
    static constexpr std::uint64_t kDrawnMs = 80;
    static constexpr float kStill = .06f, kUpright = .8f;
    static bool Up(const Pose& head, const FloorAxes& axes, const SignHand& hand, std::size_t side) {
        if (!hand.grip || !hand.free || !hand.feels_thumb || !(hand.curl.grip >= .7f) || !(hand.curl.thumb < .5f)) return false;
        const auto at = PlaceOf(head, axes, hand.grip->position, side);
        return Rotate(hand.grip->orientation, {0, 0, -1}).y >= kUpright && at.up >= -.45f && at.up <= .15f && at.ahead >= .22f && at.ahead <= .80f &&
               !StrapThere(at.up, at.ahead, at.out);
    }
    struct Side {
        std::optional<std::uint64_t> since, up;  // held still, and up at all
        Vec3 at{};
        bool said = false;
    };
    std::array<Side, 2> sides_{};
    std::optional<std::uint64_t> given_;
};

// Both open hands beside the mouth. The box is nearer to the face and higher than the guard of core/forearm_guard.h, whose
// hands were 0.15 to 0.27 below the eyes and 0.12 to 0.25 in front of them, and it is fixed to the head as the breath's spot is.
class MouthCall {
public:
    static constexpr std::uint64_t kStayMs = 350, kLeastMs = 600, kMostMs = 1500;

    // Once per frame. True while the button is to be held: as long as the hands stay, within limits.
    bool Follow(std::uint64_t now, const std::optional<Pose>& head, const SignHands& hands, bool allowed) {
        if (!allowed || !head || (called_ && now < *called_)) {
            *this = {};
            return false;
        }
        const bool there = Beside(*head, hands[0], 0) && Beside(*head, hands[1], 1);
        if (!there) {
            since_.reset();
            said_ = false;
        } else {
            if (!since_ || now < *since_) since_ = now;
            if (!said_ && !called_ && now - *since_ >= kStayMs) {
                called_ = now;
                said_ = true;
            }
        }
        if (called_ && (now - *called_ >= kMostMs || (!there && now - *called_ >= kLeastMs))) called_.reset();
        return called_.has_value();
    }
    // Both hands are there, so they are no guard.
    bool shows() const { return since_.has_value() || called_.has_value(); }

private:
    static bool Beside(const Pose& head, const SignHand& hand, std::size_t side) {
        // Not whether the game calls it free: hands that came by way of a guard are still busy with it.
        if (!hand.grip || !(hand.curl.grip <= .35f && hand.curl.index <= .35f)) return false;
        const auto at = Rotate(Conjugate(head.orientation), hand.grip->position - head.position);
        const float out = side ? at.x : -at.x;
        return out >= .04f && out <= .14f && at.y >= -.13f && at.y <= -.02f && at.z <= -.02f && at.z >= -.115f;
    }
    std::optional<std::uint64_t> since_, called_;
    bool said_ = false;
};

// The right hand puts a finger on the back of the left wrist while the wrist faces the eyes and the player looks its way.
// In his headset run S017 (36:13 to 36:31) he did it three times with the whole hand open, 2 to 9 cm from the watch for
// 1.2 to 3.4 s, and the head up to 44 degrees off it, for the eyes do the rest. Asking for a pointing hand and 35 degrees, this heard
// none of them. In the hour of that run and of the one before no other moment comes near these limits.
class WristTouch {
public:
    static constexpr std::uint64_t kLookMs = 250, kStayMs = 100;
    static constexpr float kTouch = .07f, kAway = .12f, kGaze = 47, kOpen = .35f;

    // Once per frame. True once for each touch.
    bool Follow(std::uint64_t now, const std::optional<Pose>& head, const SignHands& hands, bool allowed) {
        const auto &left = hands[0].grip, &right = hands[1].grip;
        if (!allowed || !head || !left || !right) {
            *this = {};
            return false;
        }
        const auto watch = WristPanel(*left);
        const auto tip = right->position + Rotate(right->orientation, {0, -.10f, -.03f});  // -Y runs along the fingers
        const float gap = Length(tip - watch.position);
        if (gap >= kAway) away_ = true;
        if (!facing_.Follow(head->position, watch) || !LookingAtWrist(*head, watch.position, kGaze)) {
            looked_.reset();
        } else if (!looked_ || now < *looked_) {
            looked_ = now;
        }
        // A closed left hand guards or holds something, and a right one with its trigger down too.
        const bool on = away_ && looked_ && gap <= kTouch && hands[1].curl.index <= .1f && hands[0].curl.grip <= kOpen;
        if (!on) on_.reset();
        else if (!on_ || now < *on_) on_ = now;
        if (!on || now - *looked_ < kLookMs || now - *on_ < kStayMs) return false;
        away_ = false;
        return true;
    }

private:
    WristFacing facing_;
    std::optional<std::uint64_t> looked_, on_;
    bool away_ = false;  // the finger was off the watch since the last touch
};

}  // namespace core
