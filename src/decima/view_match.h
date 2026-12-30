#pragma once

#include "core/projection.h"
#include "decima/view_source.h"

namespace decima {

// A post-build subpixel shift must explain both projection matrices.
bool SameProjectedView(const ProducedCamera& produced, const SourceView& source) noexcept;

// A finite perspective camera with the native six culling planes.
bool ValidCamera(const CameraState& camera) noexcept;

// Shared surface selectors run before the eye records exist and have only this part of the camera.
bool ValidPerspective(const ViewFrustum& view) noexcept;

// Bounds at the source near plane, in the native order top, bottom, left, right.
using SurfaceBounds = std::array<float, 4>;
std::optional<SurfaceBounds> StereoSurfaceBounds(const ViewFrustum& centre,
                                                const std::array<core::Frustum, 2>& fields, float separation) noexcept;

}  // namespace decima
