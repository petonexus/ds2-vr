#pragma once

#include <openxr/openxr.h>

#include <array>
#include <cstdint>

namespace xr {

constexpr std::size_t ProjectionLayerEyeCount = 2;

enum class ProjectionLayerStatus {
    Success,
    InvalidInput,
    InvalidExtent,
    InvalidView,
};

struct ProjectionLayerStorage {
    std::array<XrCompositionLayerProjectionView, ProjectionLayerEyeCount>
        views{};
    XrCompositionLayerProjection layer{
        XR_TYPE_COMPOSITION_LAYER_PROJECTION};

    ProjectionLayerStorage() = default;
    ProjectionLayerStorage(const ProjectionLayerStorage&) = delete;
    ProjectionLayerStorage& operator=(
        const ProjectionLayerStorage&) = delete;
    ProjectionLayerStorage(ProjectionLayerStorage&&) = delete;
    ProjectionLayerStorage& operator=(
        ProjectionLayerStorage&&) = delete;
};

ProjectionLayerStatus BuildStereoProjectionLayer(
    XrSpace space,
    XrSwapchain swapchain,
    std::uint32_t eye_width,
    std::uint32_t eye_height,
    const std::array<XrView, ProjectionLayerEyeCount>& located_views,
    ProjectionLayerStorage* output);

// The field of an image that goes on past its picture: `fov` is the field of the `width` by `height` in the middle, and each side has
// `x` or `y` pixels more. A tangent stays as wide as it was, so the picture keeps every pixel.
XrFovf WithBorder(const XrFovf& fov, std::uint32_t width, std::uint32_t height, std::uint32_t x, std::uint32_t y);

// Finite, with a unit quaternion.
bool IsPlaced(const XrPosef& pose);

const char* ProjectionLayerStatusName(
    ProjectionLayerStatus status);

} // namespace xr
