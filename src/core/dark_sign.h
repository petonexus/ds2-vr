// What tells the player in the dark after a defeat that the game goes on (issue 114). The game keeps its picture black there for ten to
// twenty seconds: a sound, the loading, its last notices, one after the other. In his test of 25 December 2026, 18:11 and 21:21, he took
// that for a game that had stopped. He sees a light as through closed eyelids that comes and goes with a slow breath, with a line under
// it, and feels a quiet heart in both hands.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>

#include "core/rumble.h"

namespace core {

class DarkSign {
public:
    static constexpr std::uint64_t kWaitMs = 1500;  // a shorter dark needs no sign, and the fall has its own sound
    static constexpr std::uint64_t kRiseMs = 1500, kBreathMs = 4000, kBeatMs = 1100;
    static constexpr std::uint64_t kLongMs = 10000;  // of dark: the words say then that it is nearly over
    static constexpr Tick kBeat{.2f, 40, 190, .12f, 35, TickRank::Message};

    struct Shown {
        float light = 0, breath = 0;  // both 0 to 1: how far it has come up, and how deep the breath is
        bool longer = false;
        Tick beat{};  // once for each beat
    };

    // Once a frame. The picture that comes back is the game's own, so the sign goes at once with the dark.
    std::optional<Shown> Follow(bool dark, std::uint64_t now) {
        if (!dark || (since_ && now < *since_)) {
            since_.reset();
            beat_.reset();
            return {};
        }
        if (!since_) since_ = now;
        const auto past = now - *since_;
        if (past < kWaitMs) return {};
        const auto up = past - kWaitMs;
        Shown sign;
        sign.light = std::min(1.f, static_cast<float>(up) / static_cast<float>(kRiseMs));
        sign.breath = .5f - .5f * std::cos(2 * std::numbers::pi_v<float> * static_cast<float>(up % kBreathMs) / static_cast<float>(kBreathMs));
        sign.longer = past >= kLongMs;
        if (!beat_ || now - *beat_ >= kBeatMs) {
            beat_ = now;
            sign.beat = kBeat;
        }
        return sign;
    }

private:
    std::optional<std::uint64_t> since_, beat_;
};

}  // namespace core
