#include "xr/projection_layer.h"

#include <cmath>
#include <limits>

namespace xr {
namespace {

constexpr float HalfPi = 1.57079632679489661923f;

bool IsFinitePose(const XrPosef& pose) {
    return std::isfinite(pose.position.x) &&
        std::isfinite(pose.position.y) &&
        std::isfinite(pose.position.z) &&
        std::isfinite(pose.orientation.x) &&
        std::isfinite(pose.orientation.y) &&
        std::isfinite(pose.orientation.z) &&
        std::isfinite(pose.orientation.w);
}

bool IsUnitQuaternion(const XrQuaternionf& orientation) {
    const float length_squared =
        orientation.x * orientation.x +
        orientation.y * orientation.y +
        orientation.z * orientation.z +
        orientation.w * orientation.w;
    return std::isfinite(length_squared) &&
        length_squared >= 0.99f && length_squared <= 1.01f;
}

bool IsValidFov(const XrFovf& fov) {
    if (!std::isfinite(fov.angleLeft) ||
        !std::isfinite(fov.angleRight) ||
        !std::isfinite(fov.angleDown) ||
        !std::isfinite(fov.angleUp)) {
        return false;
    }
    return fov.angleLeft > -HalfPi && fov.angleLeft < HalfPi &&
        fov.angleRight > -HalfPi && fov.angleRight < HalfPi &&
        fov.angleDown > -HalfPi && fov.angleDown < HalfPi &&
        fov.angleUp > -HalfPi && fov.angleUp < HalfPi &&
        fov.angleLeft < fov.angleRight &&
        fov.angleDown < fov.angleUp;
}

bool IsValidView(const XrView& view) {
    return view.type == XR_TYPE_VIEW && view.next == nullptr &&
        IsPlaced(view.pose) &&
        IsValidFov(view.fov);
}

} // namespace

XrFovf WithBorder(const XrFovf& fov, std::uint32_t width, std::uint32_t height, std::uint32_t x, std::uint32_t y) {
    if (!width || !height || (!x && !y)) return fov;
    const float left = std::tan(fov.angleLeft), right = std::tan(fov.angleRight), down = std::tan(fov.angleDown), up = std::tan(fov.angleUp);
    const float aside = (right - left) * static_cast<float>(x) / static_cast<float>(width);
    const float above = (up - down) * static_cast<float>(y) / static_cast<float>(height);
    return {std::atan(left - aside), std::atan(right + aside), std::atan(up + above), std::atan(down - above)};
}

bool IsPlaced(const XrPosef& pose) {
    return IsFinitePose(pose) && IsUnitQuaternion(pose.orientation);
}

ProjectionLayerStatus BuildStereoProjectionLayer(
    XrSpace space,
    XrSwapchain swapchain,
    std::uint32_t eye_width,
    std::uint32_t eye_height,
    const std::array<XrView, ProjectionLayerEyeCount>& located_views,
    ProjectionLayerStorage* output) {
    if (space == XR_NULL_HANDLE || swapchain == XR_NULL_HANDLE ||
        output == nullptr) {
        return ProjectionLayerStatus::InvalidInput;
    }
    constexpr std::uint32_t MaximumSignedExtent =
        static_cast<std::uint32_t>((std::numeric_limits<std::int32_t>::max)());
    if (eye_width == 0 || eye_height == 0 ||
        eye_width > MaximumSignedExtent || eye_height > MaximumSignedExtent) {
        return ProjectionLayerStatus::InvalidExtent;
    }
    for (const XrView& view : located_views) {
        if (!IsValidView(view)) {
            return ProjectionLayerStatus::InvalidView;
        }
    }

    std::array<XrCompositionLayerProjectionView, ProjectionLayerEyeCount>
        candidate_views{};
    for (std::size_t eye = 0; eye < ProjectionLayerEyeCount; ++eye) {
        XrCompositionLayerProjectionView& projection_view =
            candidate_views[eye];
        projection_view.type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
        projection_view.pose = located_views[eye].pose;
        projection_view.fov = located_views[eye].fov;
        projection_view.subImage.swapchain = swapchain;
        projection_view.subImage.imageRect.offset = {0, 0};
        projection_view.subImage.imageRect.extent = {
            static_cast<std::int32_t>(eye_width),
            static_cast<std::int32_t>(eye_height)};
        projection_view.subImage.imageArrayIndex =
            static_cast<std::uint32_t>(eye);
    }

    output->views = candidate_views;
    output->layer = {XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    output->layer.layerFlags = 0;
    output->layer.space = space;
    output->layer.viewCount =
        static_cast<std::uint32_t>(ProjectionLayerEyeCount);
    output->layer.views = output->views.data();
    return ProjectionLayerStatus::Success;
}

const char* ProjectionLayerStatusName(
    ProjectionLayerStatus status) {
    switch (status) {
    case ProjectionLayerStatus::Success:
        return "success";
    case ProjectionLayerStatus::InvalidInput:
        return "invalid_input";
    case ProjectionLayerStatus::InvalidExtent:
        return "invalid_extent";
    case ProjectionLayerStatus::InvalidView:
        return "invalid_view";
    }
    return "unknown";
}

} // namespace xr
