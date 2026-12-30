// Where the eyes are at a place of the player's room: those of the game's own body there, which sits, lies or stands by itself.
// Neither the height that the player gave the view on foot nor the taller body made for it belongs to a body on a bed.
//
// The game's own camera is no such eyes. It stands 43 cm over the shoulder joints of the body on the bed (S065/002) and
// 45 cm over those of a standing one (S066/003), where people have 25 cm. On foot the body grows up to the eyes. Here the
// eyes come down to the body, and not at all where the shoulders lie as high as the head. They stop at 28 cm: the game takes a mark
// for looked at when it is near the middle of its own camera (0xF15AF0), which stays above, so each centimetre less keeps the marks
// nearer to where the player looks.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

#include "decima/view_source.h"
#include "ds2/arm_torso.h"

namespace ds2 {

class RoomEyes {
public:
    // Once per frame with the game's own camera, and the seconds since the last one. The body breathes and leans, so its eyes are
    // followed slowly. They are only read while the game looks about level: it moves its camera ahead and down with the look, which
    // the player's own neck already does in a headset.
    // `shoulders` is how high their joints are in the world, once that is known.
    std::array<double, 3> Follow(const decima::ViewFrustum& camera, double seconds, std::optional<double> shoulders = {}, bool acting = false) {
        // A cut to a prop or the actor bending over it must not move the viewer. Tracking still
        // applies to the last seated origin in exactly the same way as before the choice.
        if (acting && at_) {
            returning_ = .35;  // the last animation frames can outlive the chosen offer
            return Placed();
        }
        constexpr double kLevel = 0.12, kGetsUp = 0.35, kSlow = 0.3;  // of the look, metres, seconds
        const auto& ahead = camera.axis_forward;
        const double level = std::hypot(ahead[0], ahead[1]);
        // As on foot: 0.55 m ahead and 0.21 m lower at 80 degrees down.
        const double down = level > 0 ? std::fmax(0., -std::atan2(static_cast<double>(ahead[2]), level)) / 1.3962634 : 0;
        auto eyes = camera.position;
        if (level > 0) {
            eyes[0] -= 0.55 * down * ahead[0] / level;
            eyes[1] -= 0.55 * down * ahead[1] / level;
            eyes[2] += 0.21 * down;
        }
        const bool moved = at_ && Apart(*at_, camera.position, eyes) > kGetsUp;
        if (moved && returning_ > 0 && seconds >= 0 && (returning_ -= seconds) > 0) return Placed();
        returning_ = 0;
        const double part = seconds > 0 ? -std::expm1(-seconds / kSlow) : 0;
        if (!at_ || moved) at_ = eyes;
        else if (std::abs(ahead[2]) < kLevel) {
            for (std::size_t i = 0; i < eyes.size(); ++i) (*at_)[i] += part * (eyes[i] - (*at_)[i]);
        }
        if (shoulders) {
            const double wanted = std::clamp((*at_)[2] - *shoulders - kOverShoulders, 0., kMostDown);
            lower_ = lower_ && !moved ? *lower_ + part * (wanted - *lower_) : wanted;
        }
        return Placed();
    }
    void Reset() { at_.reset(), lower_.reset(), returning_ = 0; }

private:
    std::array<double, 3> Placed() const {
        auto placed = *at_;
        placed[2] -= lower_.value_or(0);
        return placed;
    }
    static constexpr double kOverShoulders = kShouldersUnderEyes + .03, kMostDown = .20;  // metres
    // From the eyes that are kept to the nearest place that a camera with some of that travel, all or none has them. Beside a wall
    // or in a bed the game's camera cannot always go ahead, and that is no body that got up.
    static double Apart(const std::array<double, 3>& kept, const std::array<double, 3>& none, const std::array<double, 3>& all) {
        double along = 0, length = 0;
        for (std::size_t i = 0; i < kept.size(); ++i) {
            along += (kept[i] - none[i]) * (all[i] - none[i]);
            length += (all[i] - none[i]) * (all[i] - none[i]);
        }
        const double part = length > 0 ? std::clamp(along / length, 0., 1.) : 0;
        const auto off = [&](std::size_t i) { return kept[i] - std::lerp(none[i], all[i], part); };
        return std::hypot(off(0), off(1), off(2));
    }

    std::optional<std::array<double, 3>> at_;
    std::optional<double> lower_;  // how far the eyes are under that
    double returning_ = 0;
};

}  // namespace ds2
