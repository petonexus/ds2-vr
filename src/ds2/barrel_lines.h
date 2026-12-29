// Where the barrel of each gun is in the right hand, for a left hand that closes on it. The game tells it only while it aims,
// and the hand may close before that, so it is kept for as long as the mod runs.
#pragma once

#include <cstdint>
#include <map>
#include <optional>

#include "ds2/muzzle_view.h"

namespace ds2 {

class BarrelLines {
public:
    // Each reading of the game's muzzle, with the hand it belongs to. The gun hangs from the wrist as it was posed, which two
    // hands steer away from the controller. The line counts once it has rested there: a shot, or a body a frame behind its hand,
    // moves it.
    void See(const MuzzleReading& seen, const GunGrip& hand) {
        constexpr std::uint64_t kRestMs = 100;
        constexpr float kStill = .004f, kTurned = .9998f;  // metres, and the cosine of 1.1 degrees
        if (!hand.reached || !seen.id) return rest_.reset();
        const auto to_gun = core::Multiply(core::Conjugate(hand.model.orientation), hand.controller);
        const core::BarrelLine line{core::Rotate(to_gun, seen.line.origin), core::Rotate(to_gun, seen.line.forward)};
        const bool same = rest_ && rest_->gun == seen.id && seen.sampled >= rest_->since &&
                          core::Length(line.origin - rest_->line.origin) < kStill && core::Dot(line.forward, rest_->line.forward) > kTurned;
        if (!same) rest_ = Rest{seen.id, seen.sampled, line};
        else if (seen.sampled - rest_->since >= kRestMs) lines_[seen.id] = line;
    }
    std::optional<core::BarrelLine> Of(std::uint16_t gun) const {
        const auto line = lines_.find(gun);
        return line == lines_.end() ? std::nullopt : std::optional(line->second);
    }

    // The same in the axes of the controller that holds it now.
    std::optional<core::BarrelLine> InController(std::uint16_t gun, const GunGrip& hand) const {
        const auto line = Of(gun);
        if (!line) return {};
        const auto to_hand = core::Multiply(core::Conjugate(hand.controller), hand.model.orientation);
        return core::BarrelLine{core::Rotate(to_hand, line->origin), core::Rotate(to_hand, line->forward)};
    }

private:
    struct Rest { std::uint16_t gun; std::uint64_t since; core::BarrelLine line; };
    std::optional<Rest> rest_;
    std::map<std::uint16_t, core::BarrelLine> lines_;
};

}  // namespace ds2
