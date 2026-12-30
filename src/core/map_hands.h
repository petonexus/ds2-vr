// The game's map moved by closed hands. The game takes only a speed for it, from the left stick, and never says where the map is.
// So the map does not stick to the hand: the farther a closed hand is from where it closed, the faster the map goes that way. The
// stick moves the view over the map, so it is pushed against the hand (seen in the game, run S022, 002).
//
//   - Two closed hands hold it as a sheet: farther apart or nearer together than where they closed holds the one or the other trigger,
//     turned like a wheel they turn it by the right stick, and gone somewhere together they move it as one hand does. All at once.
//     Pushed to the right, that stick turns the map to the left before his eyes (his session S014, 44:02 of the video).
//   - A hand that opens, or that the cameras lose, stops the map in the same frame. When one of two opens, the other one goes on
//     from where it is then, so the map does not jump.
//   - The grips change the tabs of that page. A grip does so as it opens again, within `kTapMs` and with the hand not moved by
//     `kStarts`. Any other squeeze is a hand on the map, and its button never comes, also on the next page, until it opens.
//   - Only a hand that was seen open on the map can take it. A, B and Start leave the map before its page says so, and end it.
//   - The left stick wins over a hand, and the triggers of the controllers go on as they are.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <optional>

#include "core/head_moves.h"
#include "core/pad_lease.h"
#include "core/pose.h"
#include "core/world_buttons.h"

namespace core {

class MapHands {
public:
    enum class Context { World, Menu, Map };
    struct Hand {
        std::optional<Vec3> at;     // in the room, while it is tracked
        std::optional<float> grip;  // how far it is closed, while the controller says so
    };
    static constexpr float kCloses = .6f, kOpens = .4f;   // of the grip; the first is where the button of a menu goes down
    static constexpr float kStarts = .04f, kStops = .025f;  // metres from where it closed; between the two it goes on as it was
    static constexpr float kFull = .20f;                  // and here it is as fast as it gets
    static constexpr float kSpreads = .06f, kSpread = .04f;  // two hands that go somewhere together do not keep their distance to the centimetre
    static constexpr float kTurns = .21f, kTurned = .14f, kFullTurn = .8f;  // radians: 12, 8 and 46 degrees
    static constexpr float kSteers = .15f;                // metres between two hands whose line says a direction
    static constexpr float kLeast = .3f;                  // of the stick's travel, past the rest of any stick
    // Which trigger brings the map nearer. The game's own table of buttons has it so (run S023, 001).
    static constexpr std::uint8_t PadKeys::*kZoomsIn = &PadKeys::right_trigger;
    static constexpr std::uint8_t PadKeys::*kZoomsOut = &PadKeys::left_trigger;

    bool any() const { return holds_[0].from || holds_[1].from; }
    bool both() const { return holds_[0].from && holds_[1].from; }  // two closed hands hold the map
    bool moves() const { return any() && (drags_ || zooms_ || carries_ || turns_); }  // and it goes along with them, or with the one

    // Once per frame, after EarPad. Map means the map is in front with its wheel closed. `thumb`: the left stick is pushed. `both`: two
    // hands also move and turn it, and do not only zoom.
    void Follow(const std::optional<Pose>& head, const std::array<Hand, 2>& hands, Context context, bool thumb, PadSample& pad,
                bool both = true) {
        constexpr std::array<std::uint16_t, 2> kTabs{kPadLeftShoulder, kPadRightShoulder};
        const auto now = pad.time;
        const bool map = context == Context::Map;
        const bool on = map && !(pad.keys.buttons & (kPadA | kPadB | kPadStart));
        for (std::size_t side = 0; side < hands.size(); ++side) {
            const auto& hand = hands[side];
            auto& hold = holds_[side];
            // An unavailable binding cancels the gesture but cannot prove release.
            // Keep a map-owned button out of the next page until the grip opens.
            const bool bound = hand.grip && *hand.grip >= 0 && *hand.grip <= 1;
            const bool was = hold.closed;
            if (context == Context::World || (bound && *hand.grip <= kOpens)) hold.interrupted = false;
            else if (!bound && was) hold.interrupted = true;
            if (bound) {
                hold.closed = *hand.grip > (was ? kOpens : kCloses);
                hold.ours = hold.closed && (hold.ours || map);
            }
            // Count travel on the release sample too, before deciding whether this was a tap.
            if (hold.tap && hold.from && hand.at && Length(*hand.at - *hold.from) >= kStarts) hold.tap.reset();
            if (!on || !bound) {
                hold.ready = false;
                hold.Forget();
                if (!on) hold.tab_until = 0;
            } else if (!hold.closed) {
                if (hold.tap && now - *hold.tap <= kTapMs) hold.tab_until = now + kPulseMs;
                hold.Forget();
                if (*hand.grip <= kOpens) hold.ready = true;
            } else if (!was && hold.ready) {
                hold.tap = now;
                const auto axes = head ? FloorAxesOf(*head) : std::nullopt;
                if (axes && hand.at) {
                    hold.from = hand.at;
                    hold.right = axes->right;
                }
            }
            if (hold.ours || hold.interrupted || (context != Context::World && !bound))
                pad.keys.buttons &= static_cast<std::uint16_t>(~kTabs[side]);
            if (now < hold.tab_until) pad.keys.buttons |= kTabs[side];
        }
        if (this->both()) {
            Zoom(hands, pad.keys, both ? kSpreads : kStarts, both ? kSpread : kStops);
            if (both) Carry(hands, thumb, pad.sticks);
        }
        else Drag(hands, thumb, pad.sticks.left);
    }

private:
    struct Hold {
        bool closed = false;
        bool ready = false;                // it was open on this map
        bool ours = false;                 // closed on the map, so its button does not go out until it opens
        bool interrupted = false;          // a held tab button lost its binding in a menu
        std::optional<std::uint64_t> tap;  // when it closed, while it may still turn out to be a tab
        std::optional<Vec3> from;          // where it took the map
        Vec3 right{};                      // of the player as it did: the map stands before him
        std::uint64_t tab_until = 0;

        void Forget() {
            tap.reset();
            from.reset();
        }
    };

    void Zoom(const std::array<Hand, 2>& hands, PadKeys& keys, float starts, float stops) {
        drags_ = false;
        if (!hands[0].at || !hands[1].at) {
            zooms_ = false;
            return;
        }
        const float span = Length(*hands[1].at - *hands[0].at);
        if (!span_) span_ = span;
        const float grown = span - *span_;
        zooms_ = std::abs(grown) >= (zooms_ ? stops : starts);
        if (!zooms_) return;
        for (auto& hold : holds_) hold.tap.reset();
        keys.*(grown > 0 ? kZoomsIn : kZoomsOut) = 255;
    }

    // What two hands do besides: the middle between them moves the map, and the line from one to the other turns it.
    void Carry(const std::array<Hand, 2>& hands, bool thumb, PadSticks& sticks) {
        if (!hands[0].at || !hands[1].at) {
            carries_ = turns_ = false;
            return;
        }
        const auto line = *hands[1].at - *hands[0].at, middle = *hands[0].at + line * .5f;
        if (!middle_) middle_ = middle;
        const auto way = middle - *middle_;
        const float x = Dot(way, holds_[0].right), y = way.y, moved = std::hypot(x, y);
        carries_ = moved >= (carries_ ? kStops : kStarts);
        if (carries_ && !thumb) sticks.left = Against(x, y, moved);

        const float over = Dot(line, holds_[0].right);
        if (std::hypot(over, line.y) < kSteers) {
            turns_ = false;  // one behind the other, or together: that line says nothing
            return;
        }
        const float slope = std::atan2(line.y, over);
        if (!slope_) slope_ = slope;
        const float turned = std::remainder(slope - *slope_, 2 * std::numbers::pi_v<float>);
        turns_ = std::abs(turned) >= (turns_ ? kTurned : kTurns);
        if (carries_ || turns_) for (auto& hold : holds_) hold.tap.reset();
        if (!turns_ || std::hypot(sticks.right.x, sticks.right.y) > .3f * 32767) return;
        const float push = kLeast + (1 - kLeast) * std::clamp((std::abs(turned) - kTurns) / (kFullTurn - kTurns), 0.f, 1.f);
        sticks.right = {static_cast<std::int16_t>(std::lround(std::copysign(push, turned) * 32767)), 0};
    }

    // The stick that brings the map along with a hand that went this way.
    static PadStick Against(float x, float y, float moved) {
        const float push = kLeast + (1 - kLeast) * std::clamp((moved - kStarts) / (kFull - kStarts), 0.f, 1.f);
        const auto axis = [&](float part) { return static_cast<std::int16_t>(std::lround(-part / moved * push * 32767)); };
        return {axis(x), axis(y)};
    }

    void Drag(const std::array<Hand, 2>& hands, bool thumb, PadStick& stick) {
        const std::size_t side = holds_[0].from ? 0u : 1u;
        auto& hold = holds_[side];
        const auto& at = hands[side].at;
        if (span_) {  // one of two has opened
            span_.reset();
            middle_.reset();
            slope_.reset();
            zooms_ = carries_ = turns_ = false;
            if (hold.from) hold.from = at;
        }
        if (!hold.from || !at) {
            drags_ = false;
            return;
        }
        const auto way = *at - *hold.from;
        const float x = Dot(way, hold.right), y = way.y, moved = std::hypot(x, y);
        drags_ = moved >= (drags_ ? kStops : kStarts);
        if (!drags_ || thumb) return;
        stick = Against(x, y, moved);
    }

    std::array<Hold, 2> holds_{};
    std::optional<float> span_;  // between the hands as the second one closed
    std::optional<Vec3> middle_;  // and the middle of them then
    std::optional<float> slope_;  // of the line from the left to the right one, as he sees it
    bool drags_ = false, zooms_ = false, carries_ = false, turns_ = false;
};

}  // namespace core
