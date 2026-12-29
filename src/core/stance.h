// Where the player faces and stands in the game, apart from where the headset is in the room.
// Walking brings the body back under a head that has left it.
#pragma once

#include <optional>

#include "core/pose.h"
#include "core/snap_turn.h"

namespace core {

class Stance {
public:
    static constexpr float kEyeSetback = 0.1f;  // metres from Place() to OverTheBody()
    // Once per frame. The head is in the neutral frame of the session, or missing when it is not tracked. `turn` and
    // `walk` are how far the right stick is pushed to the side, and the left one to anywhere.
    void Update(const std::optional<Pose>& head, float turn, float walk, float seconds, bool can_turn = true);
    // The session has a new neutral frame: the next head stands over the body again, and the player faces the same way.
    void Centre() { body_.reset(); InterruptTurn(); }
    // A zero supplied by a menu or missing controller cannot count as a physical release.
    void InterruptTurn() { turns_.armed = false; }
    // From the middle of the body at the height of the neutral eyes, along the way the player faces.
    Pose Place(const Pose& tracked) const;
    // The view is over the body. Move the eyes and both grips back together, keeping Place() for the neck and trunk.
    Pose OverTheBody(const Pose& tracked) const;
    float degrees() const { return static_cast<float>(heading_); }  // to the right, in (-180, 180]
    // A zero rate selects the usual single snap for each push.
    void SetTurn(int degrees, float rate = 0);

private:
    float Step(float turn, float seconds, bool allowed);
    SnapTurnConfig snap_;
    SnapTurnState turns_;
    float rate_ = 0;
    double heading_ = 0;  // keep fractions across steps, including when the player switches modes
    std::optional<Vec3> body_;  // in the neutral frame of the session, level
};

}  // namespace core
