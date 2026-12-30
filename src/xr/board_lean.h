// Lean into a turn on the board. The eyes move to the side and bank the same way.
// Looking around moves the eyes in an arc even if the rider's neck stays put.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

#include "core/pad_lease.h"
#include "core/stance.h"
#include "xr/hand_steer.h"

namespace xr {

class BoardLean {
public:
    // Keep the rider's place through a pause. A lean held over it cannot take over from the thumb.
    void Interrupt() {
        if (!settled_) centre_.reset();
        armed_ = false;
        side_ = 0;
    }

    // In the room's level frame, before the right stick turns the view. The left stick is still unscaled.
    void Drive(std::uint64_t now, const core::Pose& eyes, core::PadStick& stick, bool duplicate = false) {
        if (now < last_ || now - last_ >= core::PadLease::sample_lifetime) Interrupt();
        last_ = now;
        const auto ahead = core::Rotate(eyes.orientation, {0, 0, -1});
        if (std::hypot(float(stick.x), float(stick.y)) > 3200 || ahead.z > -.80f) {
            Interrupt();
            return;
        }
        if (duplicate) return;  // a thumb correction between game ticks can cancel a lean but never start one
        const Rest here{eyes.position, eyes.position.x - core::Stance::kEyeSetback * ahead.x,
                        -core::Rotate(eyes.orientation, {1, 0, 0}).y};
        if (!settled_) {
            // The same short, still start works at seat and standing height.
            if (std::abs(here.bank) > .07f || ahead.z > -.90f) return Interrupt();
            if (!centre_ || core::Length(here.eyes - centre_->eyes) > .018f) {
                centre_ = here;
                since_ = now;
            } else if (now - since_ >= 250) settled_ = armed_ = true;
            return;
        }
        const auto offset = here.eyes - centre_->eyes;
        if (std::abs(offset.y) >= .065f) return Interrupt();  // bending the knees or rising to jump
        const float bank = here.bank - centre_->bank;
        if (!armed_) {
            armed_ = std::abs(offset.x) <= .04f && std::abs(bank) <= .055f;
            return;
        }
        // Count only displacement shared by the eyes and neck. Neither a glance nor a tilt in place steers.
        const float neck = here.neck - centre_->neck;
        const float way = offset.x * neck > 0 ? std::copysign(std::min(std::abs(offset.x), std::abs(neck)), neck) : 0.f;
        constexpr SideWay curve{.05f, .18f, .35f};
        const int side = way < 0 ? -1 : 1;
        if (std::abs(way) <= curve.rests || side * bank < (side == side_ ? .05f : .085f)) {
            side_ = 0;
            return;
        }
        if (side != side_) {
            side_ = side;
            since_ = now;
        }
        if (now - since_ < 70) return;  // ignore a brief sway
        const float turn = StickFor(HandSteer(way, curve));
        stick.x = static_cast<std::int16_t>(std::lround(turn * (turn < 0 ? 32768.f : 32767.f)));
    }

private:
    struct Rest {
        core::Vec3 eyes;
        float neck, bank;  // lateral position in metres and sine of the bank angle, both positive to the right
    };
    std::optional<Rest> centre_;
    std::uint64_t last_ = 0, since_ = 0;
    bool settled_ = false, armed_ = false;
    int side_ = 0;
};

}  // namespace xr
