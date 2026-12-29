// A hand on an edge that the game would climb onto: it closes there, stays there, and a pull down asks for the climb.
// The game finds the edge and does the climbing. Nothing here moves the player.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

#include "core/grip_sample.h"

namespace core {

// What is out while an edge is before the player. Support is for the left hand, where it takes the gun.
enum class HandsHold { Nothing, Gun, Grenade, Support };

struct Ledge {
    Vec3 at;                // the point of the edge that the game has found, where a grip would be
    Vec3 along;             // which way the edge runs, one long
    bool climbing = false;  // the player is on his way up
    bool offered = true;    // or it is where he was offered one a moment ago

    static constexpr float kAside = .60f;  // metres to each side of that point in which the edge is taken for straight
    Vec3 Nearest(Vec3 hand) const { return at + along * std::clamp(Dot(hand - at, along), -kAside, kAside); }
    float Off(Vec3 hand) const { return Length(hand - Nearest(hand)); }

    // How well a hand there could take the edge: 0 not at all, then from .3 up to 1 as it comes near. The rock keeps the body
    // away, so an arm held out to the edge takes it from farther off than one that is just about there. The eyes are at zero.
    static constexpr float kNear = .20f, kFar = .60f;  // metres from the grip to the edge
    static constexpr float kHeldOut = .30f;            // metres from the eyes toward the edge, on the level
    // With a gun out the grip aims, and he aims over the rock that he stands behind. Then only a hand that lies on it takes it.
    static constexpr float kTouch = .12f;
    // The hand that has the grenade closes to throw it too, so it has to be as near as one that is just about there. He takes it for a
    // throw 30 to 37 cm ahead and 26 to 51 below the eyes, and there his hands went 38 to 63 cm out for an edge (session of 22
    // December 2026, 22:40 to 28:37 of his voice).
    static constexpr float kHeldFarOut = .40f, kLow = -.20f;
    float Within(Vec3 hand, HandsHold out = HandsHold::Nothing) const {
        const auto edge = Nearest(hand);
        const float off = Length(hand - edge), way = std::hypot(edge.x, edge.z);
        if (out == HandsHold::Support) return 0;
        if (out == HandsHold::Gun) return off <= kTouch ? 1.f : 0.f;
        const float ahead = way > .01f ? (hand.x * edge.x + hand.z * edge.z) / way : 0;
        if (out == HandsHold::Grenade) return off <= kNear && (hand.y >= kLow || ahead >= kHeldFarOut) ? 1.f : 0.f;
        if (off <= kNear) return 1;
        if (std::abs(Dot(hand - at, along)) > kAside + kNear) return 0;  // nobody knows how the edge goes on there
        if (!(off <= kFar && ahead >= kHeldOut)) return 0;
        return .3f + .7f * (kFar - off) / (kFar - kNear);
    }
    // How bright it lights up for a hand there. "An edge always lights up, whatever is equipped": where an empty hand could take it
    // and this one has to come closer first, faintly.
    static constexpr float kFaint = .27f;
    float Light(Vec3 hand, HandsHold out) const {
        const float takes = Within(hand, out);
        return takes > 0 ? takes : (out == HandsHold::Nothing ? 1 : kFaint) * Shows(hand);
    }
    // Where no hand could take it any more it goes out over the next 10 cm. His own hands go back and forth over that border: the
    // right one was 30 to 56 cm ahead of him while he saw the light come and go (23 December 2026, 13:50 to 13:53).
    float Shows(Vec3 hand) const {
        constexpr float kSoft = .10f;
        if (const float within = Within(hand); within > 0) return within;
        const auto edge = Nearest(hand);
        const float off = Length(hand - edge), way = std::hypot(edge.x, edge.z);
        if (off <= kNear || std::abs(Dot(hand - at, along)) > kAside + kNear) return 0;
        const float ahead = way > .01f ? (hand.x * edge.x + hand.z * edge.z) / way : 0;
        const float bright = off < kFar ? .3f + .7f * (kFar - off) / (kFar - kNear) : .3f * (kFar + kSoft - off) / kSoft;
        return std::max(0.f, bright) * std::clamp((ahead - kHeldOut + kSoft) / kSoft, 0.f, 1.f);
    }
};

struct LedgeUse {
    bool both = false;                    // each hand has to hold the edge and to pull
    HandsHold out = HandsHold::Nothing;   // the pull waits until it has been put away
    bool supports = false;                // the left hand is where it takes the gun
    bool aims = false;                    // he aims, and a left hand that only rests on the rock goes on resting
    // What stands between that hand and the edge. The right one has the gun or the grenade, the left one is empty.
    HandsHold Of(std::size_t side) const {
        return side || out == HandsHold::Nothing ? out : supports ? HandsHold::Support : HandsHold::Nothing;
    }
};

// With something out only a pull says that the closed hand means the edge: until it has come down by 4 cm nothing goes away and
// nothing is pressed. The left hand may rest on the edge that long. The right one squeezes to aim as well, so its glove stays
// on the gun, and without a pull its squeeze is given back.
//
// From the maintainer's sessions of 21 and 22 December 2026: none of 37 squeezes of the right hand with a gun out came down by
// 4 cm within 300 ms, one did within 600. Of his 17 pulls with that hand at the edges of 24:05 to 29:41, 12 had come down by that
// much within 300 ms and the slowest after 578. The gun was gone 0.45 to 1.13 s after its button, and some of the pulls were over
// before that, so a pull that was made to the end is answered when the hand has opened too.
class LedgePull {
public:
    static constexpr float kOpen = .35f;  // of the grip
    static constexpr float kMeans = .04f;  // metres down from where it closed: the hand wants the edge
    static constexpr float kPull = .12f;   // and wants to climb
    static constexpr float kEnds = .10f;   // so does one that opens this far down: six of his did in mid-stroke, on the way to 17 to 25 cm
    static constexpr float kLetGo = .45f;  // metres that the controller goes farther from the edge than where it took it
    static constexpr std::uint64_t kAimsAfterMs = 300, kMeansWithinMs = 600;  // of the closed hand with the gun or the grenade
    static constexpr std::uint64_t kPressMs = 120, kSilentMs = 150, kLostMs = 300, kGapMs = 250;
    // The offer comes and goes while he stands at the rock. A hand that has the edge keeps it for that long, and its pull waits.
    static constexpr std::uint64_t kKeepsMs = 1500;

    void Interrupt() { *this = {}; }

    // Once per frame, with the hands in the frame of `ledge`: what the game's last reply said, nothing when it offers no climb. An
    // empty hand also closes on an edge that the light still shows after the offer went, and its pull waits for the next one.
    // True while the button that climbs is to be held.
    bool Step(std::uint64_t now, const GripSample& hands, std::optional<Ledge> ledge, LedgeUse use = {}) {
        if (ledge && !ledge->offered && use.out != HandsHold::Nothing) ledge.reset();
        if (last_ && (now < last_ || now - last_ > kGapMs)) Interrupt();
        last_ = now;
        if (ledge) ledge_ = ledge;
        if (ledge && ledge->offered) said_ = now;
        else if ((!ledge || Busy()) && now - said_ > (Busy() ? kKeepsMs : kSilentMs)) ledge_.reset();
        std::array<float, 2> pull{};
        for (std::size_t side = 0; side < hands_.size(); ++side) {
            Follow(hands_[side], now, hands, side, use);
            const auto& hand = hands_[side];
            if (hand.held && hands.grips[side]) pull[side] = hand.from - hands.grips[side]->position.y;
            else if (hand.ended && now - hand.ended < kPressMs) pull[side] = kPull;
        }
        const bool pulls = (use.both ? std::min(pull[0], pull[1]) : std::max(pull[0], pull[1])) >= kPull;
        if (pulls && use.out != HandsHold::Nothing) owed_ = now;
        else if (owed_ && (!ledge_ || ledge_->climbing || now - *owed_ > kKeepsMs)) owed_.reset();
        if (!holding() && !owed_) asked_.reset();
        const bool offered = ledge && ledge->offered && !ledge->climbing;
        if (!asked_ && offered && (pulls || owed_) && use.out == HandsHold::Nothing) asked_ = now;  // one hold asks once
        const bool press = asked_ && now - *asked_ < kPressMs && !(ledge_ && ledge_->climbing);
        if (asked_ && !press) owed_.reset();
        return press;
    }

    // The hands whose gloves are on the edge, the left one in bit 0.
    unsigned holding() const { return (On(hands_[0]) ? 1u : 0u) | (On(hands_[1]) ? 2u : 0u); }
    bool Has(std::size_t side) const { return hands_[side].held; }  // closed there, wherever its glove is
    // One has, or its pull waits for an answer.
    bool Busy() const { return hands_[0].held || hands_[1].held || owed_; }
    // He wants the edge, so what is out goes away.
    bool PutsAway() const { return (hands_[0].held && hands_[0].means) || (hands_[1].held && hands_[1].means) || owed_; }
    // Nobody knows yet whether the right hand closes to aim or for the edge. Its squeeze waits meanwhile.
    bool Weighs() const {
        const auto& right = hands_[1];
        return right.nears || (right.held && right.carries && !right.means && last_ - right.since < kAimsAfterMs);
    }
    // An open hand where it could take the edge. As it closes, the hold comes before anything else that a grip does.
    bool Nears(std::size_t side) const { return hands_[side].nears; }
    bool TakeClick(std::size_t side) { return std::exchange(hands_[side].click, false); }

private:
    static constexpr float kClosed = .65f, kOpens = .45f;  // of the grip
    struct Hand {
        bool open = false, held = false, click = false, nears = false;
        bool carries = false;    // it closed with the gun or the grenade in it
        bool means = false;      // it has come down since
        bool felt = false;
        float from = 0;          // how high it was when it closed
        float off = 0;           // and how far from the edge
        std::uint64_t since = 0;  // when that was, or when the hand was last open
        std::uint64_t seen = 0;   // the last sample with a pose
        std::uint64_t ended = 0;  // when it opened at the end of a pull that nothing had answered
    };
    static bool On(const Hand& hand) { return hand.held && (hand.means || !hand.carries); }

    void Follow(Hand& hand, std::uint64_t now, const GripSample& hands, std::size_t side, const LedgeUse& use) const {
        const auto& grip = hands.grips[side];
        const float curl = hands.curls[side].grip;
        const auto has = use.Of(side);
        const bool within = grip && ledge_ && !ledge_->climbing && ledge_->Within(grip->position, has) > 0;
        const bool carries = side && has != HandsHold::Nothing;
        hand.nears = false;
        if (!grip || (hands.paused >> side & 1)) {
            if (!hand.held || now - hand.seen > kLostMs) hand = {};
            return;
        }
        if (hand.held) {
            hand.seen = now;
            hand.carries = carries;
            if (use.aims && !side && !hand.means) hand.from = grip->position.y;
            hand.means |= hand.from - grip->position.y >= kMeans;
            const bool ends = curl < kOpens && ledge_ && !asked_ && hand.from - grip->position.y >= kEnds;
            if (!(curl >= kOpens) || !ledge_ || ledge_->Off(grip->position) > hand.off + kLetGo ||
                (carries && !hand.means && now - hand.since >= kMeansWithinMs)) hand = {.ended = ends ? now : 0};
            else if (On(hand) && !std::exchange(hand.felt, true)) hand.click = true;
            return;
        }
        if (curl <= kOpen) {
            hand.open = true;
            hand.nears = within;
            hand.since = now;
            return;
        }
        if (curl < kClosed) hand.nears = hand.open && within && now - hand.since < kAimsAfterMs;  // no hand closes for longer
        if (!(curl >= kClosed) || !std::exchange(hand.open, false)) return;  // a hand that closed elsewhere takes no edge in passing
        if (!within) return;
        hand = {.held = true, .click = !carries, .carries = carries, .felt = !carries,
                .from = grip->position.y, .off = ledge_->Off(grip->position), .since = now, .seen = now};
    }

    std::array<Hand, 2> hands_{};
    std::optional<Ledge> ledge_;
    std::optional<std::uint64_t> asked_, owed_;  // since when the button is down, and when a pull ended that nothing has answered
    std::uint64_t last_ = 0, said_ = 0;
};

// The trigger finger of a hand that may still take an edge. In his sessions it ran at most 71 ms ahead of the grip when the whole
// hand closed. With a gun out he pulled 123 times with the finger alone, never for less than 133 ms and 55 times for less than
// 300. So a lone finger waits for 80 ms and one that closes with the hand for as long as the squeeze. After that the pull counts
// until the finger opens, and so does one that began before there was an edge: nothing is held back twice, or fires later than that.
class FingerWait {
public:
    static constexpr std::uint64_t kLeadsMs = 80;

    // Once per frame. True while the pull has to wait.
    bool Step(std::uint64_t now, bool down, bool weighs, float grip) {
        if (down && !was_ && weighs) since_ = now;
        was_ = down;
        const auto most = grip <= LedgePull::kOpen ? kLeadsMs : LedgePull::kAimsAfterMs;
        if (since_ && (!down || !weighs || now - *since_ >= most)) since_.reset();
        return since_.has_value();
    }

private:
    bool was_ = false;
    std::optional<std::uint64_t> since_;
};

}  // namespace core
