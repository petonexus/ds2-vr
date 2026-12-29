// A piece of cargo at the waist hangs where a hand also goes for something else: for the gun at the right hip, and until R31 for the canteen at
// the left one, where it still hangs. A hand that closes there takes the piece only while he looks at it (issue 70).
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/head_moves.h"
#include "core/hip_draw.h"
#include "core/pose.h"
#include "core/wrist.h"

namespace core {

enum class HipPlace : std::uint8_t { None, Canteen, Holster };

// What else is here, for the hand 0 left and 1 right. The head and the hand in OpenXR's axes, y up. The canteen is where he closed his hand
// for it seven times on 23 December 2026, from his eyes in the axes of the floor.
inline HipPlace HipPlaceOf(const Pose& head, Vec3 hand, std::size_t side) {
    if (side) return HipDraw::AtHip(head, hand) ? HipPlace::Holster : HipPlace::None;
    constexpr Vec3 kCanteen{-.17f, -.64f, .13f};
    const auto axes = FloorAxesOf(head);
    const auto offset = hand - head.position;
    if (!axes) return HipPlace::None;
    return Length(Vec3{Dot(offset, axes->right), offset.y, -Dot(offset, axes->forward)} - kCanteen) <= .20f ? HipPlace::Canteen : HipPlace::None;
}

// Whether a hand that closed at this place means the piece whose middle is at `box`. Three times on 23 December 2026 he closed an empty
// hand at the canteen, and each time he looked 30 to 37 degrees past where a piece hangs at that hip. So a look alone does not tell
// the two apart: it is what a hand needs there to have the piece at all.
inline constexpr float kLooksAtPiece = 35;
inline bool MeansThePiece(HipPlace closed_at, const Pose& head, Vec3 box) {
    return closed_at == HipPlace::None || LookingAtWrist(head, box, kLooksAtPiece);
}

// Why the piece stayed, for the report and the log.
inline const char* PieceLeft(HipPlace closed_at) {
    return closed_at == HipPlace::Canteen   ? "it closed at the canteen, without a look at the piece at the waist"
           : closed_at == HipPlace::Holster ? "it closed at the holster, without a look at the piece at the waist"
                                            : "";
}

}  // namespace core
