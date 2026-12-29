// SPDX-License-Identifier: GPL-3.0-only
#include "decima/eye_records.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include "core/pose.h"
#include "decima/sun_shadows.h"
#include "decima/tile_view.h"

namespace decima {
namespace {

// DS2 1.10.89.0, checked against the two native builders and the layout in flat-to-3d at bf5dce6c.
constexpr std::size_t kRenderSize = 0x18;
constexpr std::size_t kFrustum = 0x20;
constexpr std::size_t kPlanes = 0x80, kPlanesBytes = 0x64;  // six planes and, after them, their number
constexpr std::size_t kViewport = 0x200;
constexpr std::size_t kPreviousViewport = 0x210;
constexpr std::size_t kCameraSnapshot = 0x430;
constexpr std::size_t kPreviousCameraSnapshot = 0x4C0;
constexpr std::size_t kCameraSnapshotBytes = 0x90;
constexpr std::size_t kFlags = 0x898;
constexpr std::size_t kIndex = 0x89C;
constexpr std::size_t kCameraBufferBytes = 0x200;
using Rect = std::array<std::int32_t, 4>;

struct alignas(16) NativeFrustum {
    std::array<double, 3> position;
    std::array<float, 3> axis_right, axis_forward, axis_up;
    std::uint32_t world_transform_padding;
    float near_plane, far_plane, top, bottom, left, right;
    std::int32_t projection_mode;
    std::uint32_t padding;
};

static_assert(sizeof(EyeRecord) == kEyeRecordBytes && alignof(EyeRecord) == 16);
static_assert(sizeof(NativeFrustum) == 0x60 && offsetof(NativeFrustum, axis_right) == 0x18 &&
              offsetof(NativeFrustum, near_plane) == 0x40 && offsetof(NativeFrustum, projection_mode) == 0x58);
static_assert(kCameraSnapshot + kCameraSnapshotBytes == kPreviousCameraSnapshot);

// Catch adjacent writes past the builder's private buffers before returning anything to the caller.
template <std::size_t Size>
struct alignas(16) Scratch {
    static constexpr std::byte kGuard{0xE7};
    std::array<std::byte, 16> before;
    std::array<std::byte, Size> bytes{};
    std::array<std::byte, 16> after;

    Scratch() {
        before.fill(kGuard);
        after.fill(kGuard);
    }
    bool Intact() const noexcept {
        const auto marked = [](std::byte value) { return value == kGuard; };
        return std::ranges::all_of(before, marked) && std::ranges::all_of(after, marked);
    }
};

using CameraScratch = Scratch<kCameraBufferBytes>;
using RecordScratch = Scratch<kEyeRecordBytes>;
static_assert(offsetof(CameraScratch, bytes) == 16 && offsetof(CameraScratch, after) == 16 + kCameraBufferBytes);
static_assert(offsetof(RecordScratch, bytes) == 16 && offsetof(RecordScratch, after) == 16 + kEyeRecordBytes);

bool Read(const void* source, auto& value) noexcept {
    SIZE_T copied = 0;
    return source && ReadProcessMemory(GetCurrentProcess(), source, &value, sizeof value, &copied) &&
           copied == sizeof value;
}

template <class T>
T Field(const EyeRecord& record, std::size_t offset) noexcept {
    T value;
    std::memcpy(&value, record.bytes.data() + offset, sizeof value);
    return value;
}

void Store(RecordScratch& record, std::size_t offset, const auto& value) noexcept {
    std::memcpy(record.bytes.data() + offset, &value, sizeof value);
}

bool Finite(const auto& values) noexcept {
    return std::ranges::all_of(values, [](auto value) { return std::isfinite(value); });
}

std::optional<NativeFrustum> PackFrustum(const EyeRecord& source, const ViewFrustum& view) noexcept {
    const auto vector = [](const std::array<float, 3>& axis) { return core::Vec3{axis[0], axis[1], axis[2]}; };
    const auto right = vector(view.axis_right);
    const auto forward = vector(view.axis_forward);
    const auto up = vector(view.axis_up);
    constexpr float epsilon = 0.001f;
    const auto unit = [](core::Vec3 axis) { return std::abs(core::Length(axis) - 1) < epsilon; };
    const float width = view.right - view.left;
    const float height = view.top - view.bottom;
    if (view.projection_mode != 0 || !Finite(view.position) ||
        !unit(right) || !unit(forward) || !unit(up) || !(core::Length(core::Cross(right, forward) - up) < epsilon) ||
        !(view.near_plane > 0 && view.far_plane > view.near_plane && std::isfinite(view.far_plane)) ||
        !(width > 0 && height > 0 && std::isfinite(width) && std::isfinite(height))) return {};

    const auto native = Field<NativeFrustum>(source, kFrustum);
    return NativeFrustum{view.position, view.axis_right, view.axis_forward, view.axis_up,
                         native.world_transform_padding, view.near_plane, view.far_plane,
                         view.top, view.bottom, view.left, view.right, view.projection_mode, native.padding};
}

std::int64_t ViewportWidth(const Rect& rect) noexcept {
    return static_cast<std::int64_t>(rect[2]) - rect[0];
}

std::optional<std::array<Rect, 2>> SplitViewport(const Rect& native) noexcept {
    const auto [x0, y0, x1, y1] = native;
    const auto width = ViewportWidth(native);
    const auto height = static_cast<std::int64_t>(y1) - y0;
    const auto half_width = EyeSplit(width);
    if (half_width <= 64 || height <= 0 ||
        width > (std::numeric_limits<std::int32_t>::max)() || height > (std::numeric_limits<std::int32_t>::max)()) return {};
    const auto split = x0 + static_cast<std::int32_t>(half_width);
    return std::array{Rect{x0, y0, split, y1}, Rect{split, y0, x1, y1}};
}

bool SetCamera(CameraStateSetFromFrustum& builder, void* state, const void* frustum) noexcept {
    __try {
        return builder(state, frustum);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool MakeRecord(RecordFromCamera& builder, void* record, const void* state, const void* viewport) noexcept {
    __try {
        builder(record, state, viewport);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool BuildRecord(const EyeRecord& source, const NativeFrustum& native, const ViewFrustum& view,
                 const Rect& viewport, std::int32_t index, EyeRecordBuilders builders, const EyeRecord* last_frame, EyeRecord& result) noexcept {
    CameraScratch camera;
    if (!SetCamera(*builders.set_from_frustum, camera.bytes.data(), &native) || !camera.Intact()) return false;
    const auto state = CameraFromCopy(camera.bytes);
    // RecordFromCamera copies plane_count entries before it writes the viewport. Validate before calling it.
    if (!state || state->frustum != view || state->plane_count <= 0 || state->plane_count > 6 ||
        !Finite(state->planes) || !Finite(state->camera_to_projected) || !Finite(state->world_to_projected)) return false;

    RecordScratch record;
    record.bytes = source.bytes;
    alignas(16) const Rect builder_viewport = viewport;
    if (!MakeRecord(*builders.record_from_camera, record.bytes.data(), camera.bytes.data(), &builder_viewport) ||
        !record.Intact() || !camera.Intact()) return false;
    const auto produced = ProducedFromCopy(record.bytes);
    if (!produced || produced->camera != *state || produced->viewport != viewport) return false;

    Store(record, kRenderSize, std::uint64_t{});
    // The rectangle of the pair before, as the game keeps it for its own changing resolution: its passes find their last picture by it.
    Store(record, kPreviousViewport, last_frame ? Field<Rect>(*last_frame, kViewport) : viewport);
    Store(record, kIndex, index);
    const auto& before = last_frame ? last_frame->bytes : record.bytes;
    std::copy_n(before.data() + kCameraSnapshot, kCameraSnapshotBytes,
                record.bytes.data() + kPreviousCameraSnapshot);
    result.bytes = record.bytes;
    return true;
}

using Plane = std::array<float, 4>;

double Projection(const Plane& plane, const auto& vector) noexcept {
    return double(plane[0]) * vector[0] + double(plane[1]) * vector[1] + double(plane[2]) * vector[2];
}

// Inward world-space normal of a plane through the eye and its left edge.
Plane LeftPlane(const ViewFrustum& view, float tangent) noexcept {
    Plane plane{};
    const auto scale = 1.0f / std::sqrt(1.0f + tangent * tangent);
    for (int i = 0; i < 3; ++i) plane[i] = (view.axis_right[i] - tangent * view.axis_forward[i]) * scale;
    plane[3] = static_cast<float>(-Projection(plane, view.position));
    return plane;
}

// The projection must start at the atlas origin, but the extra strip to the left of BOTH
// eyes is invisible. Trim only the matching world-space culling plane on the private copy.
// The same planes are later lent to shared terrain selection, so keep the union of both eyes.
void LimitStereoCull(EyeRecord& record, const ViewFrustum& wide, const ViewFrustum& left,
                     const ViewFrustum& right) noexcept {
    if (left.axis_right != right.axis_right || left.axis_forward != right.axis_forward || left.axis_up != right.axis_up ||
        left.near_plane != right.near_plane || left.left >= 0 || right.left >= 0 || left.right <= 0 || right.right <= 0 ||
        Field<int>(record, kPlanes + 6 * sizeof(Plane)) != 6) return;

    // Allow 1/16 of the wider eye beyond the outermost ray for filter footprints and jitter.
    const float guard = std::max(left.right - left.left, right.right - right.left) / 16;
    const float edge = std::min(left.left, right.left) - guard;
    if (!(edge > wide.left)) return;
    const auto expected = LeftPlane(wide, wide.left / wide.near_plane);
    auto plane = LeftPlane(left, edge / left.near_plane);
    // Translate past both eye origins. Extra 5 cm protects close objects and float rounding.
    const auto origin = std::min(Projection(plane, left.position), Projection(plane, right.position));
    plane[3] = static_cast<float>(.05 - origin);
    if (!Finite(plane) || !Finite(expected) || !(origin + plane[3] > 0)) return;
    // Require a positive slope along the limiting rays, even with a slightly non-orthogonal basis.
    const auto slope = Projection(plane, left.axis_forward) * left.near_plane +
                       Projection(plane, left.axis_right) * std::min(left.left, right.left);
    const auto vertical = std::max({std::abs(left.top), std::abs(left.bottom), std::abs(right.top), std::abs(right.bottom)});
    if (!(Projection(plane, left.axis_right) > 0 && slope > vertical * std::abs(Projection(plane, left.axis_up)))) return;

    std::size_t match = 0;
    for (std::size_t i = 0; i < 6; ++i) {
        const auto at = kPlanes + i * sizeof(Plane);
        const auto old = Field<Plane>(record, at);
        if (std::abs(old[0] - expected[0]) > .0001f || std::abs(old[1] - expected[1]) > .0001f ||
            std::abs(old[2] - expected[2]) > .0001f || std::abs(old[3] - expected[3]) > .01f) continue;
        if (match) return;
        match = at;
    }
    if (match) std::memcpy(record.bytes.data() + match, plane.data(), sizeof plane);
}

// The field of the right tile as that of the whole target, with every ray of the tile where it was.
ViewFrustum Widened(ViewFrustum eye, const Rect& viewport, const Rect& right) noexcept {
    const double tile = static_cast<double>(ViewportWidth(right));
    const double before = (static_cast<double>(ViewportWidth(viewport)) - tile) / tile;
    eye.left = static_cast<float>(eye.left - before * (static_cast<double>(eye.right) - eye.left));
    return eye;
}

// The picture that a pair with one eye of this width is told of: as if a second one of the same width stood beside it.
Rect Told(const Rect& viewport, std::int32_t lone_width) noexcept {
    return lone_width > 0 ? Rect{viewport[0], viewport[1], viewport[0] + 2 * (lone_width / 8 * 8), viewport[3]} : viewport;
}

}  // namespace

std::optional<EyeRecords> BuildEyeRecords(const void* source, const ViewFrustum& left, const ViewFrustum& right,
                                         EyeRecordBuilders builders, EyeProjection projection,
                                         const EyeRecords* last_frame, std::int32_t lone_width) noexcept {
    EyeSourceSet set;
    EyeRecord base;
    if (!builders.set_from_frustum || !builders.record_from_camera || !Read(source, set) ||
        set.count != 1 || set.size < set.count || !Read(set.records, base) || Field<std::int32_t>(base, kIndex) != 0) return {};

    const auto viewport = Told(Field<Rect>(base, kViewport), lone_width);
    const auto viewports = SplitViewport(viewport);
    if (!viewports) return {};
    const auto fit = [&](ViewFrustum eye, const Rect& tile) {
        if (projection == EyeProjection::FitSideBySide) {
            const double width_fraction = static_cast<double>(ViewportWidth(tile)) /
                                          static_cast<double>(ViewportWidth(viewport));
            const double horizontal_extent = static_cast<double>(eye.right) - eye.left;
            eye.right = static_cast<float>(0.5 * horizontal_extent * width_fraction);
            eye.left = -eye.right;
        }
        return eye;
    };
    const auto left_view = fit(left, (*viewports)[0]);
    const auto right_tile = fit(right, (*viewports)[1]);
    const auto right_view = Widened(right_tile, viewport, (*viewports)[1]);
    const auto left_native = PackFrustum(base, left_view);
    const auto right_native = PackFrustum(base, right_view);
    if (!left_native || !right_native) return {};

    EyeRecords pair;
    if (!BuildRecord(base, *right_native, right_view, viewport, 0, builders,
                     last_frame ? &last_frame->records[0] : nullptr, pair.records[0]) ||
        !BuildRecord(base, *left_native, left_view, (*viewports)[0], 1, builders,
                     last_frame ? &last_frame->records[1] : nullptr, pair.records[1])) return {};
    if (projection == EyeProjection::PreserveFrusta) LimitStereoCull(pair.records[0], right_view, left_view, right_tile);
    pair.flags = Field<std::int32_t>(pair.records[0], kFlags) | Field<std::int32_t>(pair.records[1], kFlags);
    if (sun::Listening()) sun::Observe(base, pair);
    return pair;
}

std::optional<EyeRecord> BuildFirstRecord(const void* record, const FirstEye& eye, EyeRecordBuilders builders) noexcept {
    EyeRecord base;
    if (!builders.set_from_frustum || !builders.record_from_camera || !Read(record, base) || Field<std::int32_t>(base, kIndex) != 0) return {};
    const auto viewport = Told(Field<Rect>(base, kViewport), eye.alone ? eye.width : 0);
    const auto viewports = SplitViewport(viewport);
    if (!viewports) return {};
    const auto view = eye.alone ? eye.view : Widened(eye.view, viewport, (*viewports)[1]);
    const auto native = PackFrustum(base, view);
    EyeRecord first;
    if (!native || !BuildRecord(base, *native, view, eye.alone ? (*viewports)[0] : viewport, 0, builders, nullptr, first)) return {};
    // The game's own size stays: this record is read as it is, and the grains divide their viewport by it. In a pair the game fills in a zero.
    std::copy_n(base.bytes.data() + kRenderSize, sizeof(std::uint64_t), first.bytes.data() + kRenderSize);
    return first;
}

bool LendPlanes(const void* source, const EyeRecord& right) noexcept {
    EyeSourceSet set;
    std::int32_t index = -1;
    if (!Read(source, set) || set.count != 1 || !Read(static_cast<const std::byte*>(set.records) + kIndex, index) || index != 0) return false;
    __try {
        std::memcpy(static_cast<std::byte*>(const_cast<void*>(static_cast<const void*>(set.records))) + kPlanes, right.bytes.data() + kPlanes, kPlanesBytes);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

EyeSourceSet EyeRecords::LeftAlone() & noexcept {
    const std::int32_t first = 0;
    std::memcpy(records[1].bytes.data() + kIndex, &first, sizeof first);
    tiles::NoteAlone(records[1]);
    return {1, 1, &records[1], flags, 0};
}

}  // namespace decima
