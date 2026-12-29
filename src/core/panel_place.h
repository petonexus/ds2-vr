// The mod's panel in the headset: where it stands before the player, and where a hand points on it.
#pragma once

#include <cstdint>
#include <optional>

#include "core/eyes.h"

namespace core {

// A flat rectangle. `pose` is its centre, and its front faces +Z of the pose. Metres, in OpenXR axes (+Y up, -Z forward).
struct PanelPlane {
    Pose pose;
    float width, height;
};

inline constexpr float kPanelReach = 5.0f;  // metres: a hand points at the panel no farther than this

// `distance` from the head, `below_degrees` under the level of the eyes, in the direction the head faces along the level:
// its -Z flattened, or when the head looks straight down or up, its top. Upright except that it leans back to face the eyes.
// However the head is tilted or rolled, the panel stands in the same place.
PanelPlane PanelBefore(const EyePair& eyes, float distance, float below_degrees, float width, float height);
std::optional<PanelPlane> LabelAbovePreview(const Pose& head, Vec3 target, float aspect);

// The number that counts down to a photo: below the middle of the view, where it hides little of what the photo is of, and it goes with
// the head.
PanelPlane CountBelow(const Pose& head);

// Pixels from the top left of a picture `columns` by `rows` that fills the panel, and metres along the ray.
struct PanelPoint {
    float x, y, distance;
};

// The ray leaves `aim` along its -Z. None when it misses, meets the back of the panel, points away from it, or is
// farther than kPanelReach.
std::optional<PanelPoint> PointOn(const PanelPlane& plane, const Pose& aim, std::uint32_t columns, std::uint32_t rows);

// The point of the panel at a pixel of its picture: the inverse of PointOn, for trials.
Vec3 PlaceOn(const PanelPlane& plane, float x, float y, std::uint32_t columns, std::uint32_t rows);

}  // namespace core
