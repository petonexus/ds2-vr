// Where the left hand holds a gun that the right one has drawn. The game hangs the gun from the right hand, so the left one
// goes where the gun is: on the fore-end of a long gun, or wrapped around the right hand on a pistol.
#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

#include "core/arm_ik.h"

namespace core {

// Poses as the controllers give them, in OpenXR's grip axes. The arms put the hand's knuckles on -Y, and the game's gun lies
// along them; the palm of the right hand faces -X. The supporting palm (+X) wraps a pistol from the side but cradles
// a fore-end from below: rotate it about the barrel towards the gun's up (-Z). The grenade launcher has an upright handle
// on a bar to its left, so a fist closes around that from the side as on a pistol.
inline Pose SupportGrip(const Pose& right, bool long_gun, bool launcher = false) {
    constexpr float kForeEnd = 0.3f, kBeside = 0.05f;  // metres along the barrel, and across from the right palm
    constexpr float half = 0.70710678f;
    const Vec3 offset = long_gun ? Vec3{launcher ? -.10f : 0, -kForeEnd, 0} : Vec3{-kBeside, 0, 0};
    const auto palm = long_gun && !launcher ? Multiply(right.orientation, {0, half, 0, half}) : right.orientation;
    return {palm, right.position + Rotate(right.orientation, offset)};
}

// A heavy machine gun hangs from the right fist by a handle, so its barrel lies along the thumb and not along the knuckles.
// The support hand rests on the forward handle. The local pose below is the reference for that grip.
inline constexpr Pose kHeavyGunHold{{-.165f, -.184f, -.324f, -.913f}, {-.158f, -.104f, -.772f}};

// Which way a gun points in the axes of the right grip, by the place of its left hand there.
inline Vec3 BarrelTowards(Vec3 place) {
    return -place.z > std::abs(place.y) && -place.z > std::abs(place.x) ? Vec3{0, 0, -1} : Vec3{0, -1, 0};
}

// How far a closing left hand is from the place it takes. A long gun is deep along its barrel, so that axis counts half:
// the hand may close anywhere along the fore-end of a rifle, a shotgun or a heavy weapon, but never beside the barrel.
inline float DistanceAlongGun(const Pose& right, Vec3 left, Vec3 place, Vec3 axis = {0, -1, 0}) {
    const auto off = left - place;
    const auto barrel = Rotate(right.orientation, axis);
    return Length(off - barrel * (Dot(off, barrel) * .5f));
}
inline float SupportDistance(const Pose& right, Vec3 left, bool long_gun, bool launcher = false) {
    const auto place = SupportGrip(right, long_gun, launcher).position;
    return long_gun ? DistanceAlongGun(right, left, place) : Length(left - place);
}

// Where a closing left hand takes a long gun, whatever the game knows of its barrel: 17 cm around the line of the barrel, from
// beside the right hand to 75 cm ahead of it. The maintainer closed his hand 13 times from 12:41 to 12:59 of the session of 22
// December 2026, over the receiver, over the barrel and as far as 69 cm ahead, and each of them lies in here.
inline bool AroundLongGun(const Pose& right, Vec3 left) {
    constexpr float kAround = .17f, kFarthest = .75f, kUp = .04f;  // the barrel runs above the right palm
    const auto at = Rotate(Conjugate(right.orientation), left - right.position) + Vec3{0, 0, kUp};
    const float ahead = std::clamp(-at.y, 0.f, kFarthest);
    return Length(at + Vec3{0, ahead, 0}) <= kAround;
}

// Whether a left hand that closes there takes the gun in the right one, as the arms decide it, and so nothing beside the gun.
enum class GunShape { Pistol, Long, Handle, Heavy, Cord };  // by the place of the left hand
inline bool TakesTheGun(const Pose& right, Vec3 left, GunShape shape) {
    constexpr float kNear = .20f, kFarHandle = .28f;
    if (shape == GunShape::Cord) return true;  // its other end is in the left hand, wherever that is
    if (shape == GunShape::Heavy)
        return DistanceAlongGun(right, left, Placed(right, kHeavyGunHold).position, {0, 0, -1}) <= kFarHandle;
    return SupportDistance(right, left, shape != GunShape::Pistol, shape == GunShape::Handle) <= kNear ||
           (shape == GunShape::Long && AroundLongGun(right, left));
}

// And whether it goes for the next magazine at the belt. The maintainer closed there 62 to 73 cm below his eyes and at most 23
// ahead of them (session of 22 December 2026), and on an edge never more than 53 below. The eyes are at zero.
inline bool AtTheBelt(Vec3 left) { return left.y < -.57f && -left.z < .30f; }

// Both gesture recognition and the visible support hand use the same starting region.
inline std::optional<float> ForeEndStart(const Pose& right, Vec3 left) {
    const auto reach = Dot(left - right.position, Rotate(right.orientation, {0, -1, 0}));
    if (reach >= .265f && reach <= .41f && Length(left - SupportGrip(right, true).position) <= .12f) return reach;
    return {};
}

// Behind the fore-end, where the bolt of a long gun is. The maintainer closes on the bolt 13 to 20 cm ahead of his right hand
// and on the fore-end from 32 cm.
inline bool AtReceiver(const Pose& right, Vec3 left) {
    return Dot(left - right.position, Rotate(right.orientation, {0, -1, 0})) < .26f;
}

// The left hand on the bolt, in the axes of the right grip: palm half up, the knuckles ahead, as he held it for ten seconds to
// show it. The place is that of the bolt of model 158, measured in both eyes. `slide` is how far the bolt has come back.
inline Pose BoltHold(float slide) {
    const Vec3 palm{0, .2520f, -.9677f}, fingers{0, -.9677f, -.2520f};
    return {FromAxes(palm, fingers * -1, Cross(palm, fingers * -1)), {-.05f, -.21f + slide, -.065f}};
}

// How far back the bolt is for a hand that has pulled so far. It gives a little against its spring, and goes all the way at the
// click, which is when the game moves the gun's own bolt.
inline float BoltSlide(float pulled) {
    constexpr float kClick = .11f, kGives = .25f, kBack = .09f;  // the first is core::BoltPull's own length of the pull
    return pulled < kClick ? std::max(0.f, pulled) * kGives : kBack;
}

// The strand attaches at an angle in the right fist. Align that axis and the left fist with the span.
// Close together the controllers decide. Keep each controller's roll around the strand.
inline Pose CordGrip(const Pose& own, const Pose& other, bool right) {
    const auto span = own.position - other.position;
    const auto length = Length(span);
    if (!std::isfinite(length) || length <= 0.08f) return own;
    const auto z = span * (1 / length);
    // Start with the strand horizontal in the controller's axes, then swing it onto the line.
    // Projecting the thumb onto the line's normal plane would flip the fist on a vertical pull.
    constexpr float half = 0.70710678f;
    const auto level = Multiply(own.orientation, {0, right ? half : -half, 0, half});
    auto turn = Multiply(RotationBetween(Rotate(level, {0, 0, 1}), z), level);
    // Rotation from the measured local strand direction (-0.514, 0.537, -0.669) to grip -Z.
    if (right) turn = Multiply(turn, {-0.293962f, -0.281394f, 0, 0.913457f});
    return {length < 0.16f ? Between(own.orientation, turn, (length - 0.08f) / 0.08f) : turn, own.position};
}

}  // namespace core
