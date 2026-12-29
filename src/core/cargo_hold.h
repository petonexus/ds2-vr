// Where a hand takes a piece of cargo: by the game's own handle first, else by the nearest edge of its box.
#pragma once

#include <cstdint>
#include <optional>

#include "core/hand_grab.h"
#include "core/pose.h"

namespace core {

// Initial values for headset evaluation.
inline constexpr float kHandleReach = .16f;  // from the palm or the glove to the bar of the handle
inline constexpr float kHandleHalf = .09f;   // of that bar, at most: 23 cm long on a case of 56 cm (video of 23 December, 23:57)
inline constexpr float kEdgeReach = .06f;    // along the face that the hand touches, to the edge
inline constexpr float kInsideReach = .12f;  // straight to the edge, from a hand in the box: nothing real stops a hand at its face
inline constexpr float kHandSpan = .18f;     // a face no wider than this has no middle: a hand reaches from edge to edge
inline constexpr float kBesideAFace = .03f;  // from the hand to the edge of the piece next to a face that refused it

struct CargoGrip {
    enum class By : std::uint8_t { Handle, Edge };
    By by;
    Vec3 at;    // the handle, or the point of the edge, in the space of the palm
    float gap;  // from the hand to it: straight to a handle, along the face to an edge
};

// The nearest point of the box's surface, from inside it too.
Vec3 NearestOn(Vec3 point, const CargoBox& box);
// Of the twelve edges of the box, the point nearest to `point`.
Vec3 NearestEdge(Vec3 point, const CargoBox& box);

// The nearest point of the bar of a handle whose middle is at `handle`. It lies along the longer side of the face that it is on.
Vec3 NearestOnHandle(Vec3 point, const CargoBox& box, Vec3 handle);

// How a hand that closes here takes this piece, or nothing in the middle of a face, away from its handle and its edges.
// `handle` is where the game hangs the piece by, in the space of the palm.
std::optional<CargoGrip> ChooseCargoGrip(Vec3 palm, std::optional<Vec3> glove, const CargoBox& box, std::optional<Vec3> handle);

// A pose the other way round: `parent` in the axes of what it carries.
Pose Inverse(const Pose& pose);

// The game hangs a piece at `local` from a hook in the hand. This is the `local` that leaves it where it was in the wrist when
// the hand closed on it. `hook` is in the wrist too.
Pose StackedAsTaken(const Pose& hook, const Pose& taken);

}  // namespace core
