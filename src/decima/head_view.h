// A relative OpenXR head or eye pose applied to a copy of the native camera.
#pragma once

#include "core/pose.h"
#include "decima/view_source.h"

namespace decima {

std::optional<ViewFrustum> TransformView(const ViewFrustum& native, const core::Pose& delta) noexcept;
std::optional<ViewFrustum> TrackHead(const ViewFrustum& native, const core::Pose& delta) noexcept;
// How `to` is turned as seen from `from`: TransformView(from, {that}) looks where `to` does.
std::optional<core::Quat> TurnBetween(const ViewFrustum& from, const ViewFrustum& to) noexcept;

}  // namespace decima
