// Copied observations of the game's camera and view records.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "core/pose.h"
#include "decima/signatures.h"

namespace decima {

// DS2 1.10.89.0. The first two arguments are RenderSystem and its source set.
using SourceSetConsumer = std::uint64_t(void*, const void*, void*, void*, void*, void*, void*, void*);
using CameraStateSetFromFrustum = bool(void* state, const void* frustum);
using ViewRecordProducer = void(void* owner, const void* configuration, std::int32_t index, void* record, void* context);

inline constexpr Signature kViewRecordProducer{
    "ViewRecordProducer",
    "40 53 56 57 41 54 41 55 41 56 41 57 B8 B0 12 00 00 E8 8A DA 41 02 48 2B E0 C5 F8 29 B4 24 A0 12 00 00"};

struct ViewFrustum {
    std::array<double, 3> position;
    std::array<float, 3> axis_right, axis_forward, axis_up;
    float near_plane, far_plane, top, bottom, left, right;
    std::int32_t projection_mode;
    bool operator==(const ViewFrustum&) const = default;
};

struct CameraState {
    ViewFrustum frustum;
    std::int32_t plane_count;
    std::array<float, 24> planes;  // six planes, four coefficients per plane
    std::array<float, 16> camera_to_projected, world_to_projected;  // column-major
    bool operator==(const CameraState&) const = default;
};

struct SourceView {
    std::int32_t index, flags;
    std::array<std::int32_t, 4> viewport;  // x0, y0, x1, y1
    CameraState camera;
};

struct SourceViews {
    std::int32_t count, size, flags;
    // A single record is safe to sample without guessing the main view of a native multi-view set.
    std::optional<SourceView> view;
};

struct ProducedCamera {
    CameraState camera;
    std::array<std::int32_t, 4> viewport;
};

struct FrustumCopy {
    alignas(16) std::array<std::byte, 0x60> bytes;
    ViewFrustum view;
};

// The head moves in `neutral` when there is one, with its lens, and otherwise in the native view.
std::optional<FrustumCopy> CopyFrustumWithHeadPose(const void* native, const core::Pose& delta,
                                                   const ViewFrustum* neutral = nullptr) noexcept;
bool IsMainViewBuilderCall() noexcept;

std::optional<SourceViews> ReadSourceViews(const void* source) noexcept;
std::optional<ViewFrustum> ReadViewFrustum(const void* frustum) noexcept;
// Only for private copies in owned storage. Native pointers still require the checked readers below.
std::optional<CameraState> CameraFromCopy(std::span<const std::byte> bytes) noexcept;
std::optional<ProducedCamera> ProducedFromCopy(std::span<const std::byte> bytes) noexcept;
std::optional<CameraState> ReadCameraState(const void* state) noexcept;
std::optional<ProducedCamera> ReadProducedCamera(const void* record) noexcept;

}  // namespace decima
