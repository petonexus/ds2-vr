#include "decima/view_source.h"

#include "decima/head_view.h"

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace decima {
namespace {

// Layout of the input to SourceSetConsumer on DS2 1.10.89.0. See flat-to-3d at bf5dce6c.
struct NativeSet {
    std::int32_t count, size;
    const void* records;
    std::int32_t flags;
    std::uint32_t padding;
};

struct NativeFrustum {
    std::array<double, 3> position;
    std::array<float, 3> axis_right, axis_forward, axis_up;
    std::uint32_t world_transform_padding;
    float near_plane, far_plane, top, bottom, left, right;
    std::int32_t projection_mode;
    std::uint32_t padding;
};

struct NativeCameraState {
    NativeFrustum frustum;
    std::array<float, 24> planes;
    std::int32_t plane_count;
    std::byte world_to_camera_and_padding[0x110 - 0xC4];
    std::array<float, 16> camera_to_projected;
    std::byte projected_to_camera_and_padding[0x1A0 - 0x150];
    std::array<float, 16> world_to_projected;
};

struct NativeCameraRecord {
    std::byte size_override_and_header[0x20];
    NativeCameraState camera;
    std::array<std::int32_t, 4> viewport;
};

struct NativeRecordPrefix {
    NativeCameraRecord camera;
    std::byte view_state[0x898 - 0x210];
    std::int32_t flags, index;
};

static_assert(sizeof(NativeSet) == 0x18 && offsetof(NativeSet, records) == 0x08 && offsetof(NativeSet, flags) == 0x10);
static_assert(sizeof(NativeFrustum) == 0x60 && offsetof(NativeFrustum, axis_right) == 0x18 &&
              offsetof(NativeFrustum, near_plane) == 0x40 && offsetof(NativeFrustum, projection_mode) == 0x58);
static_assert(offsetof(NativeCameraState, planes) == 0x60 && offsetof(NativeCameraState, plane_count) == 0xC0 &&
              offsetof(NativeCameraState, camera_to_projected) == 0x110 &&
              offsetof(NativeCameraState, world_to_projected) == 0x1A0 && sizeof(NativeCameraState) == 0x1E0);
static_assert(offsetof(NativeCameraRecord, camera) == 0x20 && offsetof(NativeCameraRecord, viewport) == 0x200 &&
              sizeof(NativeCameraRecord) == 0x210);
static_assert(offsetof(NativeRecordPrefix, flags) == 0x898 && offsetof(NativeRecordPrefix, index) == 0x89C &&
              sizeof(NativeRecordPrefix) == 0x8A0);

bool Read(const void* source, auto& value) noexcept {
    SIZE_T copied = 0;
    return source && ReadProcessMemory(GetCurrentProcess(), source, &value, sizeof(value), &copied) &&
           copied == sizeof(value);
}

ViewFrustum Copy(const NativeFrustum& f) {
    return {f.position, f.axis_right, f.axis_forward, f.axis_up, f.near_plane, f.far_plane,
            f.top, f.bottom, f.left, f.right, f.projection_mode};
}

CameraState Copy(const NativeCameraState& state) {
    CameraState result{Copy(state.frustum), state.plane_count, {}, state.camera_to_projected, state.world_to_projected};
    if (state.plane_count >= 0 && state.plane_count <= 6) {
        std::copy_n(state.planes.begin(), static_cast<std::size_t>(state.plane_count) * 4, result.planes.begin());
    }
    return result;
}

}  // namespace

std::optional<SourceViews> ReadSourceViews(const void* source) noexcept {
    NativeSet set;
    if (!Read(source, set)) return {};
    SourceViews result{set.count, set.size, set.flags, {}};
    if (set.count != 1) return result;

    NativeRecordPrefix record;
    if (!Read(set.records, record)) return result;
    result.view = SourceView{record.index, record.flags, record.camera.viewport, Copy(record.camera.camera)};
    return result;
}

std::optional<FrustumCopy> CopyFrustumWithHeadPose(const void* native, const core::Pose& delta,
                                                   const ViewFrustum* neutral) noexcept {
    NativeFrustum source;
    if (!Read(native, source)) return {};
    if (neutral) {
        source.position = neutral->position;
        source.axis_right = neutral->axis_right;
        source.axis_forward = neutral->axis_forward;
        source.axis_up = neutral->axis_up;
        source.near_plane = neutral->near_plane;  // the game's own scope brings it close
        source.top = neutral->top;
        source.bottom = neutral->bottom;
        source.left = neutral->left;
        source.right = neutral->right;
    }
    const auto view = TrackHead(Copy(source), delta);
    if (!view) return {};

    source.position = view->position;
    source.axis_right = view->axis_right;
    source.axis_forward = view->axis_forward;
    source.axis_up = view->axis_up;
    FrustumCopy copy;
    std::memcpy(copy.bytes.data(), &source, sizeof(source));
    copy.view = *view;
    return copy;
}

bool IsMainViewBuilderCall() noexcept {
    // RtlCaptureStackBackTrace unwinds through the detour and its dispatcher to the native producer.
    // In this build, 0x6AB405 is the return address of the primary producer's call at 0x6AB400.
    const auto main = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const auto return_to_producer = reinterpret_cast<const void*>(main + 0x6AB405);
    void* stack[24]{};
    const auto depth = CaptureStackBackTrace(0, static_cast<DWORD>(std::size(stack)), stack, nullptr);
    return std::find(stack, stack + depth, return_to_producer) != stack + depth;
}

std::optional<ViewFrustum> ReadViewFrustum(const void* frustum) noexcept {
    NativeFrustum native;
    if (!Read(frustum, native)) return {};
    return Copy(native);
}

std::optional<CameraState> CameraFromCopy(std::span<const std::byte> bytes) noexcept {
    NativeCameraState native;
    if (bytes.size() < sizeof native) return {};
    std::memcpy(&native, bytes.data(), sizeof native);
    return Copy(native);
}

std::optional<ProducedCamera> ProducedFromCopy(std::span<const std::byte> bytes) noexcept {
    NativeCameraRecord native;
    if (bytes.size() < sizeof native) return {};
    std::memcpy(&native, bytes.data(), sizeof native);
    return ProducedCamera{Copy(native.camera), native.viewport};
}

std::optional<CameraState> ReadCameraState(const void* state) noexcept {
    NativeCameraState native;
    if (!Read(state, native)) return {};
    return Copy(native);
}

std::optional<ProducedCamera> ReadProducedCamera(const void* record) noexcept {
    NativeCameraRecord native;
    if (!Read(record, native)) return {};
    return ProducedCamera{Copy(native.camera), native.viewport};
}

}  // namespace decima
