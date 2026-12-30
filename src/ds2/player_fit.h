// The player's fit as the rest of the mod reads it: one copy, which the panel sets when the session opens and at each change,
// and whoever needs a value takes once per frame.
#pragma once

#include <optional>

#include "core/fit.h"
#include "core/head_sample.h"

namespace ds2 {

core::Fit PlayerFit();  // the standard fit until the panel has set one
core::MenuButton PlayerMenuBinding() noexcept;  // also read when the game lays out a button prompt
void SetPlayerFit(const core::Fit& fit);
// The render scale is kept twice: the mod's own frames have one of their own. A session says which it draws at before it makes the
// panel, so another kind of frames, or none after a failure, brings back the usual one.
void UseOwnRenderScale(bool own);
core::FitKey RenderScaleKey();

struct HeightReference {
    bool truck = false;
    std::optional<int> standing_cm;
    bool board = false;
    bool known = false;
    bool motorcycle = false;
    bool room = false;  // the player's room in the ship, where no height of the fit counts

    core::CalibrationPosture Posture() const {
        using core::CalibrationPosture;
        if (!known) return CalibrationPosture::Unknown;
        if (room) return CalibrationPosture::Room;
        if (truck) return CalibrationPosture::Truck;
        if (motorcycle) return CalibrationPosture::Motorcycle;
        return board ? CalibrationPosture::Board : CalibrationPosture::Walking;
    }

    core::FitKey Key() const {
        using enum core::FitKey;
        if (truck) return TruckSeat;
        if (motorcycle) return MotorcycleSeat;
        return board ? BoardHeight : CameraHeight;
    }
};
// Publish the camera's actual posture and pick up the latest fit under the same lock.
core::Fit CameraFit(double now, HeightReference reference);
HeightReference LastHeight(double now);

}  // namespace ds2
