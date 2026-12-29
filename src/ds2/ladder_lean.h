// The player within reach of the ladder that they climb.
//
// The mod stands the view upright over the player's feet, and a ladder leans away from there. At 47 degrees its bars were 95 cm from
// the eyes and 86 from the shoulders, and the gloves stopped 34 to 45 cm short of them (S036/013). Here the eyes come
// straight towards the ladder and stay level. The hips keep off the rungs, so the trunk leans with the ladder and the view does not.
//
// A ladder on uneven ground also leans to one side. In the headset test of 24 December 2026 that was 13 degrees, and the upright view
// had the rungs 40 cm to the right of the eyes the whole way up. So the eyes also go sideways, to the line that the feet climb by.
#pragma once

#include <array>
#include <optional>

#include "core/arm_ik.h"
#include "decima/arm_pose.h"
#include "decima/ladder_place.h"
#include "decima/view_source.h"

namespace ds2 {

// The ladder before a climber, in model space.
struct Rungs {
    core::Vec3 normal, up;  // one metre long: towards the player, and along the rails
    float root = 0;         // metres along the normal from the ladder to where the body stands. Below zero when that is behind it
    float Off(core::Vec3 at) const { return core::Dot(at, normal) + root; }
};

// Nothing for a body that does not face the ladder yet, or for one so flat that nobody hangs from it.
std::optional<Rungs> RungsBefore(const decima::LadderPlace& ladder, const decima::BodyFrame& body) noexcept;

// Metres from the ladder to eyes whose shoulders have its bars within reach.
float EyesOffRungs(core::Vec3 normal) noexcept;

// Metres sideways and level, in the world, from eyes upright over a body to the line up a ladder that leans to one side.
core::Vec3 ToTheClimb(const decima::LadderPlace& ladder, const decima::BodyFrame& body, const std::array<double, 3>& eyes) noexcept;

// Where the lower end of a trunk goes that would stand upright in the ladder: back from it, about the shoulders.
core::Vec3 OffTheRungs(const Rungs& rungs, core::Vec3 shoulders, core::Vec3 hips) noexcept;

class LadderEyes {
public:
    // Once for each frame, with the view upright over the body and the time in seconds. The way there and back takes a moment. While
    // the player does not look through this view it waits, and then makes up for that time. The game shows its own camera for more
    // than a second when the player gets on, so nothing is seen to move there.
    decima::ViewFrustum Follow(decima::ViewFrustum view, const std::optional<decima::LadderPlace>& ladder,
                               const std::optional<decima::BodyFrame>& body, double now, bool seen) noexcept;

private:
    // Off the top the game puts the root of the body almost a metre higher from one frame to the next, and the view with it
    // (S052/005). What a frame moves beyond a climber's hurry comes after it here, within half a second.
    void Leap(const std::array<double, 3>& to, double now, bool seen) noexcept;

    core::Vec3 by_{};  // in the world, all the way
    double part_ = 0, at_ = -1;
    std::array<double, 3> last_{};         // where the view last was without any of this
    core::Vec3 behind_{}, catching_{};     // metres that the view is still behind that, and how they change in a second
    double frame_ = -1, climbed_ = -1e9;  // when that was, and when there was last a ladder
};

}  // namespace ds2
