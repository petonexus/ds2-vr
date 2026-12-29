#pragma once

#include "decima/view_source.h"

namespace decima {

// A post-build subpixel shift must explain both projection matrices.
bool SameProjectedView(const ProducedCamera& produced, const SourceView& source) noexcept;

// A finite perspective camera with the native six culling planes.
bool ValidCamera(const CameraState& camera) noexcept;

// Shared surface selectors run before the eye records exist and have only this part of the camera.
bool ValidPerspective(const ViewFrustum& view) noexcept;

}  // namespace decima
