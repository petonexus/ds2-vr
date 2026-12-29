// Both arms thrown up during a run: a jump, as in the player's own two (session S006, 1900 s and 1906 s). His hands
// went from the hips to over the eyes in a quarter of a second, at more than 4 m/s.
//
//   - In a run one hand is up while the other is down, and the one that is up stays below the chin. So both have to come up
//     together, from the belt to over the eyes. Forearms raised as a shield stop in front of the face.
//   - The arms wind up behind the hips first, for about half a second. They do not run then, and a hand may be out of sight.
//     So a run that has just ended still counts.
//   - One throw is one jump. Both hands come down before the next.
//   - A gun in the hand goes up with it: 32 to 39 cm over the eyes in his two tries (session S007, voice 2455 s and 2472 s).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace core {

class ArmJump {
public:
    static constexpr std::uint64_t kRiseMs = 350, kRunMs = 900, kPulseMs = 120, kAirMs = 800;

    // Once per frame, with the hands and the head as the room has them. `runs` is whether the player runs now, and `free`
    // whether his hands are free for this and the stick says where to. `anyway` lets this frame's throw count without a run. True
    // while the jump's button is to be held.
    bool Follow(std::uint64_t now, const std::optional<Vec3>& head, const std::array<std::optional<Vec3>, 2>& hands, bool runs, bool free,
                bool anyway = false) {
        if (now < last_) *this = {};
        last_ = now;
        if (!free) low_ = {};
        if (free && runs) ran_ = now;
        bool up = true;
        for (std::size_t side = 0; side < hands.size(); ++side) {
            if (!head || !hands[side]) {
                up = false;
                continue;
            }
            const float height = hands[side]->y - head->y;
            if (height < kBelt) low_[side] = now;
            up = up && height > kOver && low_[side] && now - *low_[side] <= kRiseMs;
        }
        if (free && up && (anyway || (ran_ && now - *ran_ <= kRunMs))) {
            jumped_ = now;
            low_ = {};
        }
        return jumped_ && now - *jumped_ < kPulseMs;
    }
    // The arms are up for the jump, and for nothing else that raised arms can mean.
    bool InAir(std::uint64_t now) const { return jumped_ && now >= *jumped_ && now - *jumped_ < kAirMs; }

private:
    static constexpr float kBelt = -.50f, kOver = .05f;  // metres from the middle between the eyes
    std::array<std::optional<std::uint64_t>, 2> low_{};  // when each hand was last at the belt
    std::optional<std::uint64_t> ran_, jumped_;
    std::uint64_t last_ = 0;
};

}  // namespace core
