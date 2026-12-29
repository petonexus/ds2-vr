// The height of the view on foot, before the player's own adjustment: 1.72 m, the game's standing eyes. The body is made to
// whatever height comes out of it (ds2/body_lift.h), and not the other way round.
#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

#include "core/steady_eye.h"
#include "ds2/steady_camera.h"

namespace ds2 {

// Once the player has stood still, SteadyEye keeps the view at the height of this camera's own standing eyes, up to 1.85 m
// (`standing_cm`, empty until measured). It takes off what is over 1.72, so that the view stands there whatever the camera.
inline double FootEyesDrop(std::optional<int> standing_cm) {
    return standing_cm ? std::max(0.0, *standing_cm / 100.0 - core::SteadyEye::kStanding) : 0.0;
}

class FootEyes {
public:
    // An aligned native view can have exactly the same origin as the result of Follow. Use its placement result.
    decima::ViewFrustum Lower(decima::ViewFrustum placed, bool followed_body, CameraPosture posture,
                              std::optional<int> standing_cm, double now) {
        // The measured height arrives at once and the view blends up to it over a short while (SteadyEye's level, 0.15 s).
        // Take the drop at that pace and preserve the partial blend across a gap, as SteadyEye does.
        const double wanted = FootEyesDrop(standing_cm), passed = now - at_;
        if (at_ < 0 || !standing_cm) drop_ = wanted;
        else if (passed >= 0 && passed < 0.25) drop_ += (1 - std::exp(-passed / 0.15)) * (wanted - drop_);
        at_ = now;
        const bool elsewhere = posture == CameraPosture::Truck || posture == CameraPosture::Rider || posture == CameraPosture::Board ||
                               posture == CameraPosture::Room;
        if (!elsewhere && followed_body) placed.position[2] -= drop_;
        return placed;
    }

private:
    double drop_ = 0, at_ = -1;
};

}  // namespace ds2
