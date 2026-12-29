// Where the head was for the pair before, for the frames that the mod makes between two pairs.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

#include "core/pose.h"

namespace core {

// Takes a point that stands still from the eye at `now` to the same eye at `then`: three rows, the last column is the way.
inline std::array<float, 12> SeenBefore(const Pose& now, const Pose& then) {
    const auto back = Conjugate(then.orientation);
    const auto turn = Multiply(back, now.orientation);
    const auto x = Rotate(turn, {1, 0, 0}), y = Rotate(turn, {0, 1, 0}), z = Rotate(turn, {0, 0, 1});
    const auto way = Rotate(back, now.position - then.position);
    return {x.x, y.x, z.x, way.x, x.y, y.y, z.y, way.y, x.z, y.z, z.z, way.z};
}

// The same by the turn alone. The headset turns a picture to where the head looks by now, but cannot move it. So the turn stays out of
// what goes on between two pairs, and the way of the head is in it, as if the player had walked: a rock beside him goes past evenly.
inline std::array<float, 12> TurnedBefore(const Pose& now, const Pose& then) {
    return SeenBefore({now.orientation, {}}, {then.orientation, {}});
}
// From where the eye sees the picture made at `part` between the two pairs, for an eye that looks as in the newest.
inline Vec3 PlaceAt(const Vec3& before, const Vec3& newest, float part) { return newest + (before - newest) * (1 - part); }

// Where the hands hold the controllers and how, in the space of the head. None: nobody knows.
using Grips = std::array<std::optional<Pose>, 2>;

// How a hand went between two pairs, in the axes of an eye of the newest: from where it is there to where the eye had it in the pair before
// (metres), and its turn from now back to then (radians about an axis). What it holds goes the same way, and his sleeve does not: `fingers` is where
// they point in the newest, by which the wrist is known.
struct HandWay {
    Vec3 way, turn, fingers;
};
inline HandWay WayOfHand(const Pose& eye, const Pose& eye_before, const Pose& hand, const Pose& hand_before) {
    const auto into = Conjugate(eye.orientation);
    auto turn = Multiply(hand_before.orientation, Conjugate(hand.orientation));
    if (turn.w < 0) turn = {-turn.x, -turn.y, -turn.z, -turn.w};
    const Vec3 axis{turn.x, turn.y, turn.z};
    const float half = Length(axis), angle = 2 * std::atan2(half, turn.w);
    return {Rotate(into, (hand_before.position - eye_before.position) - (hand.position - eye.position)), Rotate(into, axis * (half > 1e-6f ? angle / half : 2)),
            Rotate(into, Rotate(hand.orientation, {0, -1, 0}))};
}

// Where these eyes have his body. The neck is what the head turns about and what the chest hangs from, whichever way he looks, so the chest goes as
// the neck does, and the hands stay where they are in the room. A hand that nobody sees hangs at his side. `look`: how he looks. Eyes that a picture is drawn from look to
// where he will by the time that it is seen, and with that the neck went along with every turn of the head.
struct UpperBody {
    std::array<Vec3, 2> hands;
    Vec3 chest, neck;  // chest: the middle between the shoulders
};
inline UpperBody BodyUnder(const Pose& left_eye, const Pose& right_eye, const Quat& look, const Grips& grips, const Vec3& neck_from_eyes, float shoulders_under_neck) {
    const auto neck = (left_eye.position + right_eye.position) * .5f + Rotate(look, neck_from_eyes);
    const auto chest = neck - Vec3{0, shoulders_under_neck, 0}, x = Rotate(look, {1, 0, 0});
    const Vec3 right = Vec3{x.x, 0, x.z} * (1 / std::max(Length({x.x, 0, x.z}), 1e-3f)), down{0, -.55f, 0};
    return {{grips[0] ? grips[0]->position : chest - right * .25f + down, grips[1] ? grips[1]->position : chest + right * .25f + down}, chest, neck};
}

// How far each eye has gone on from where a picture has it, as far as that picture is moved for it. The headset turns a picture to the newest
// look but does not move it, so what stands near went along with the head for the 80 ms that a pair takes to be seen: 9 pixels at 60 cm in
// a quarter of his sessions of 24 December 2026. The small sway of a head that stands still counts for nothing, and the pair's own picture
// stays as the game drew it. All of it counts from 8 mm, and 4 cm at most. 10 cm are no way, but a place that was lost or set anew.
// What comes after the two eyes, as the neck, goes by the same share of its own way.
template <std::size_t N>
std::array<Vec3, N> GoneOn(const std::array<Vec3, N>& seen, const std::array<Vec3, N>& now) {
    constexpr float kSway = .004f, kAll = .008f, kMost = .04f, kJump = .1f;  // metres
    std::array<Vec3, N> way{};
    for (std::size_t i = 0; i < N; ++i) way[i] = now[i] - seen[i];
    const float gone = std::max(Length(way[0]), Length(way[1]));
    if (!(gone > kSway && gone < kJump)) return {};
    const float t = std::min((gone - kSway) / (kAll - kSway), 1.f), share = t * t * (3 - 2 * t) * std::min(kMost / gone, 1.f);
    for (auto& each : way) each = each * share;
    return way;
}

}  // namespace core
