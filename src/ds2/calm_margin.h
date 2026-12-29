// The room that TurnLens adds for turns, only while there is a turn that needs it. It spreads the same pixels over more of the
// view: in the headset session of 22 December it was on in 90% of the frames and took a tenth of the pixels per degree. The field
// never gets smaller than the headset's. Only for pictures drawn ahead of the head (xr/head_lead.h): without that a turn of 40
// degrees/s would show three degrees past the picture.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "core/eyes.h"
#include "ds2/eyes.h"

namespace ds2 {

class CalmMargin {
    static constexpr float kCalm = 25, kTurning = 60;    // degrees/s of the head: nothing of the margin yet, all of it
    static constexpr float kHold = .5f, kClosing = .5f;  // seconds, and the part of the way back in one: no pumping between looks

public:
    // `whole` is the field that the headset asks for and `guard` the one that TurnLens makes of it for the same head. A stick that
    // turns the player (`heading`, degrees) gets the whole margin at once.
    EyeLens Of(const EyeLens& whole, const EyeLens& guard, core::Quat head, float heading, std::int64_t time) {
        const float dt = static_cast<float>(time - time_) * 1e-9f;
        const auto change = core::Multiply(core::Conjugate(head_), head);
        const bool known = time_ > 0 && dt > 0 && dt < .1f, turned = heading != heading_;
        head_ = head;
        heading_ = heading;
        time_ = time;
        if (!known) {  // after a gap nobody knows how fast the head is
            open_ = 1;
            hold_ = kHold;
            return guard;
        }
        const float sine = std::sqrt(change.x * change.x + change.y * change.y + change.z * change.z);
        const float speed = 2 * std::atan2(sine, std::abs(change.w)) * 57.29578f / dt;
        const float turn = turned ? 1 : std::clamp((speed - kCalm) / (kTurning - kCalm), 0.f, 1.f);
        hold_ = turn >= open_ ? kHold : std::max(0.f, hold_ - dt);
        open_ = turn >= open_ ? turn : hold_ > 0 ? open_ : std::max(turn, open_ - dt * kClosing);
        const float part = open_ * open_ * (3 - 2 * open_);
        EyeLens drawn = guard;
        for (int eye = 0; eye < 2; ++eye) {
            const auto &from = whole.fields[eye], &to = guard.fields[eye];
            auto& f = drawn.fields[eye];
            f.left = std::lerp(from.left, to.left, part);
            f.right = std::lerp(from.right, to.right, part);
            f.down = std::lerp(from.down, to.down, part);
            f.up = std::lerp(from.up, to.up, part);
        }
        return drawn;
    }

private:
    core::Quat head_{};
    float heading_ = 0, open_ = 0, hold_ = 0;
    std::int64_t time_ = 0;
};

}  // namespace ds2
