#include "xr/projection_layer.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        std::exit(1);
    }
}

XrView View(float eye_x, float horizontal_bias) {
    XrView view{XR_TYPE_VIEW};
    view.pose.orientation.w = 1.0f;
    view.pose.position.x = eye_x;
    view.fov.angleLeft = -0.8f + horizontal_bias;
    view.fov.angleRight = 0.8f + horizontal_bias;
    view.fov.angleDown = -0.75f;
    view.fov.angleUp = 0.75f;
    return view;
}

bool HasSentinel(const xr::ProjectionLayerStorage& storage) {
    return storage.layer.viewCount == 99 &&
        storage.views[0].subImage.imageArrayIndex == 99;
}

void SetSentinel(xr::ProjectionLayerStorage* storage) {
    storage->layer.viewCount = 99;
    storage->views[0].subImage.imageArrayIndex = 99;
}

} // namespace

int main() {
    using namespace xr;

    const XrSpace space = reinterpret_cast<XrSpace>(std::uintptr_t{0x1000});
    const XrSwapchain swapchain = reinterpret_cast<XrSwapchain>(std::uintptr_t{0x2000});
    const std::array<XrView, ProjectionLayerEyeCount> views{
        View(-0.032f, -0.03f),
        View(0.032f, 0.03f),
    };
    ProjectionLayerStorage storage{};
    auto status = BuildStereoProjectionLayer(
        space, swapchain, 2064, 2208, views, &storage);
    Require(status == ProjectionLayerStatus::Success,
            "valid stereo layer builds");
    Require(storage.layer.type ==
                XR_TYPE_COMPOSITION_LAYER_PROJECTION &&
                storage.layer.next == nullptr &&
                storage.layer.layerFlags == 0 &&
                storage.layer.space == space &&
                storage.layer.viewCount == ProjectionLayerEyeCount &&
                storage.layer.views == storage.views.data(),
            "projection layer owns stable in-object view storage");
    for (std::size_t eye = 0; eye < ProjectionLayerEyeCount; ++eye) {
        const auto& projection_view = storage.views[eye];
        Require(projection_view.type ==
                    XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW &&
                    projection_view.next == nullptr &&
                    projection_view.subImage.swapchain == swapchain &&
                    projection_view.subImage.imageRect.offset.x == 0 &&
                    projection_view.subImage.imageRect.offset.y == 0 &&
                    projection_view.subImage.imageRect.extent.width == 2064 &&
                    projection_view.subImage.imageRect.extent.height == 2208 &&
                    projection_view.subImage.imageArrayIndex == eye &&
                    projection_view.pose.position.x == views[eye].pose.position.x &&
                    projection_view.fov.angleLeft == views[eye].fov.angleLeft,
                "each eye maps to its matching full-size array layer");
    }

    SetSentinel(&storage);
    Require(BuildStereoProjectionLayer(
                XR_NULL_HANDLE, swapchain, 2064, 2208, views, &storage) ==
                ProjectionLayerStatus::InvalidInput &&
                HasSentinel(storage),
            "null space is rejected atomically");
    Require(BuildStereoProjectionLayer(
                space, XR_NULL_HANDLE, 2064, 2208, views, &storage) ==
                ProjectionLayerStatus::InvalidInput &&
                HasSentinel(storage),
            "null swapchain is rejected atomically");
    Require(BuildStereoProjectionLayer(
                space, swapchain, 2064, 2208, views, nullptr) ==
                ProjectionLayerStatus::InvalidInput,
            "null output is rejected");
    Require(BuildStereoProjectionLayer(
                space, swapchain, 0, 2208, views, &storage) ==
                ProjectionLayerStatus::InvalidExtent &&
                HasSentinel(storage),
            "zero extent is rejected atomically");
    Require(BuildStereoProjectionLayer(
                space, swapchain,
                static_cast<std::uint32_t>(
                    (std::numeric_limits<std::int32_t>::max)()) + 1u,
                2208, views, &storage) ==
                ProjectionLayerStatus::InvalidExtent,
            "extent must fit the signed OpenXR rectangle");

    auto invalid_views = views;
    invalid_views[0].type = XR_TYPE_UNKNOWN;
    Require(BuildStereoProjectionLayer(
                space, swapchain, 2064, 2208, invalid_views, &storage) ==
                ProjectionLayerStatus::InvalidView &&
                HasSentinel(storage),
            "wrong view structure type is rejected atomically");
    invalid_views = views;
    invalid_views[0].next = reinterpret_cast<void*>(0x1);
    Require(BuildStereoProjectionLayer(
                space, swapchain, 2064, 2208, invalid_views, &storage) ==
                ProjectionLayerStatus::InvalidView,
            "unexpected view extension chain is rejected");
    invalid_views = views;
    invalid_views[1].pose.orientation.w = 0.5f;
    Require(BuildStereoProjectionLayer(
                space, swapchain, 2064, 2208, invalid_views, &storage) ==
                ProjectionLayerStatus::InvalidView,
            "non-unit view orientation is rejected");
    invalid_views = views;
    invalid_views[0].pose.position.z =
        std::numeric_limits<float>::quiet_NaN();
    Require(BuildStereoProjectionLayer(
                space, swapchain, 2064, 2208, invalid_views, &storage) ==
                ProjectionLayerStatus::InvalidView,
            "non-finite view pose is rejected");
    invalid_views = views;
    invalid_views[1].fov.angleLeft = invalid_views[1].fov.angleRight;
    Require(BuildStereoProjectionLayer(
                space, swapchain, 2064, 2208, invalid_views, &storage) ==
                ProjectionLayerStatus::InvalidView,
            "unordered view FOV is rejected");

    // An image with a border: each pixel spans as much of the view as before, and none of the picture's own is lost.
    const auto fov = views[0].fov, wide = WithBorder(fov, 2000, 1600, 500, 100);
    const float pixel_x = (std::tan(fov.angleRight) - std::tan(fov.angleLeft)) / 2000, pixel_y = (std::tan(fov.angleUp) - std::tan(fov.angleDown)) / 1600;
    const auto close = [](float a, float b) { return std::abs(a - b) < 1e-5f; };
    Require(close(std::tan(wide.angleLeft), std::tan(fov.angleLeft) - 500 * pixel_x) &&
                close(std::tan(wide.angleRight), std::tan(fov.angleRight) + 500 * pixel_x) &&
                close(std::tan(wide.angleUp), std::tan(fov.angleUp) + 100 * pixel_y) &&
                close(std::tan(wide.angleDown), std::tan(fov.angleDown) - 100 * pixel_y),
            "a border widens the field and leaves the picture where it was");
    const auto same = WithBorder(fov, 2000, 1600, 0, 0);
    Require(same.angleLeft == fov.angleLeft && same.angleRight == fov.angleRight && same.angleUp == fov.angleUp && same.angleDown == fov.angleDown,
            "without a border the field stays the same to the last bit");

    Require(std::string(ProjectionLayerStatusName(
                ProjectionLayerStatus::InvalidView)) ==
                "invalid_view",
            "projection-layer telemetry names remain stable");

    std::cout << "[PASS] OpenXR projection layer maps two validated eyes to two array layers.\n";
    return 0;
}
