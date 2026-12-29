// A tracked pull can ask the native ladder for a single step.
// This never catches, releases or jumps from a ladder. The game owns those actions.
#pragma once

#include <array>
#include <cmath>
#include <optional>

#include "core/grip_sample.h"

namespace core {

class LadderPull {
public:
    void Interrupt() {
        ready_ = {};
        anchored_ = {};
        pulls_ = {};
        until_ = 0;
    }

    enum class Direction { Rest, Up, Down };

    Direction Step(std::uint64_t now, const Pose& head, const GripSample& hands, bool fresh) {
        const auto stop = [&] { Interrupt(); return Direction::Rest; };
        if (now < last_ || now - last_ > 75) Interrupt();
        last_ = now;
        for (std::size_t i = 0; i < 2; ++i) {
            const auto curl = hands.curls[i];
            if (!hands.grips[i] || !(curl.grip >= 0 && curl.grip <= 1 && curl.index >= 0 && curl.index < .1f) ||
                !std::isfinite(Length(hands.grips[i]->position - head.position))) return stop();
        }
        const bool overlapped = hands.curls[0].grip > .3f && hands.curls[1].grip > .3f;
        const bool anchored = anchored_[0] || anchored_[1];
        if (overlapped && !anchored && !pulls_[0] && !pulls_[1]) return stop();
        for (std::size_t side = 0; side < 2; ++side) {
            const auto grip = hands.curls[side].grip;
            const auto hand = hands.grips[side]->position;
            auto& pull = pulls_[side];
            if (grip <= .3f) {
                anchored_[side] = false;
                ready_[side] = true;
                pull.reset();
                continue;
            }
            if (overlapped && !anchored && !pull) {
                ready_[side] = false;  // only the already tracked pull may qualify until another opening
                continue;
            }
            if (ready_[side] && grip >= .75f) {
                ready_[side] = false;
                pull = Catch(now, head, hand, side);
            } else if (pull && (grip < .60f || !pull->Follow(head.position, hand) ||
                               (!anchored_[side] && now - pull->time > 950))) {
                if (anchored_[side]) return stop();
                pull.reset();
            }
        }
        if (until_) {
            if (const auto& pull = pulls_[pressing_]; now < until_ && pull) return pull->direction;
            pulls_[pressing_].reset();
            // A rejected sample can end the old pull, but only a delivered zero separates two requests.
            if (fresh) until_ = 0;
            return Direction::Rest;
        }
        if (!fresh) return Direction::Rest;
        for (std::size_t side = 0; side < 2; ++side) {
            const auto& pull = pulls_[side];
            if (!pull || !pull->Ready(now)) continue;
            anchored_[side] = true;
            pressing_ = side;
            until_ = now + 270;  // the game ramps up from rest both ways
            return pull->direction;
        }
        return Direction::Rest;
    }

private:
    struct Start {
        std::uint64_t time;
        Vec3 head, hand, last;
        Direction direction;
        unsigned advances = 0;

        float Travel(float from, float to) const { return direction == Direction::Up ? from - to : to - from; }

        bool Follow(Vec3 eye, Vec3 at) {
            const auto diff = at - hand;
            const float advance = Travel(last.y, at.y);
            if (Length(eye - head) > .13f || Length(at - last) > .13f ||
                std::hypot(diff.x, diff.z) > .15f || advance < -.04f || Travel(hand.y, at.y) < -.055f) return false;
            if (advance > .004f) ++advances;
            last = at;
            return true;
        }

        bool Ready(std::uint64_t now) const { return Travel(hand.y, last.y) >= .20f && now - time >= 140 && advances >= 4; }
    };

    static std::optional<Start> Catch(std::uint64_t now, const Pose& head, Vec3 hand, std::size_t side) {
        auto forward = Rotate(head.orientation, {0, 0, -1});
        forward.y = 0;
        const auto level = Length(forward);
        if (!(level > .7f && level < 1.01f)) return {};
        forward = forward * (1.f / level);
        const auto offset = hand - head.position;
        const float depth = Dot(offset, forward);
        const float across = Dot(offset, Cross(forward, {0, 1, 0})) * (side ? 1.f : -1.f);
        if (offset.y < -.40f || offset.y > .40f || depth < .22f || depth > .67f || across < -.05f || across > .43f)
            return {};
        // Descending starts below the upward catch zone. Raising a grip already used for climbing cannot reverse the step.
        const auto direction = offset.y < -.16f ? Direction::Down : Direction::Up;
        return Start{now, head.position, hand, hand, direction};
    }

    std::array<std::optional<Start>, 2> pulls_{};
    std::array<bool, 2> ready_{}, anchored_{};
    std::uint64_t last_ = 0, until_ = 0;
    std::size_t pressing_ = 0;
};

}  // namespace core
