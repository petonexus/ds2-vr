#include "decima/eye_records.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <span>

namespace {
using namespace decima;
using Rect = std::array<std::int32_t, 4>;

enum class Failure { None, SetFirst, SetSecond, RecordFault, BadRecord, BadPlaneCount, StateOverrun, RecordOverrun };
Failure failure = Failure::None;
int set_calls = 0;
int record_calls = 0;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "eye records: %s\n", why);
    std::exit(1);
}

template <class T>
void Put(void* base, std::size_t offset, const T& data) {
    std::memcpy(static_cast<std::byte*>(base) + offset, &data, sizeof data);
}
template <class T>
T Get(const void* base, std::size_t offset) {
    T result{};
    std::memcpy(&result, static_cast<const std::byte*>(base) + offset, sizeof result);
    return result;
}

bool SetCamera(void* camera, const void* frustum) {
    ++set_calls;
    Check(reinterpret_cast<std::uintptr_t>(camera) % 16 == 0, "camera buffer is aligned");
    Check(reinterpret_cast<std::uintptr_t>(frustum) % 16 == 0, "frustum buffer is aligned");
    if ((failure == Failure::SetFirst && set_calls == 1) || (failure == Failure::SetSecond && set_calls == 2)) return false;
    std::memcpy(camera, frustum, 0x60);
    std::array<float, 24> planes{};
    for (std::size_t i = 0; i < planes.size(); i += 4) planes[i] = 1.0f;
    Put(camera, 0x60, planes);
    Put(camera, 0xC0, std::int32_t{failure == Failure::BadPlaneCount ? 7 : 6});
    std::array<float, 16> projection{};
    projection[0] = projection[5] = projection[10] = projection[15] = 1.0f;
    projection[8] = static_cast<float>(Get<double>(frustum, 0));
    Put(camera, 0x110, projection);
    Put(camera, 0x1A0, projection);
    if (failure == Failure::StateOverrun)
        *reinterpret_cast<std::byte*>(reinterpret_cast<std::uintptr_t>(camera) + 0x200) = std::byte{};
    return true;
}

void MakeRecord(void* record, const void* camera, const void* viewport) {
    ++record_calls;
    Check(reinterpret_cast<std::uintptr_t>(record) % 16 == 0, "native record is aligned");
    Check(reinterpret_cast<std::uintptr_t>(viewport) % 16 == 0, "viewport buffer is aligned");
    if (failure == Failure::RecordFault && record_calls == 2) RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
    std::memcpy(static_cast<std::byte*>(record) + 0x20, camera, 0x1E0);
    const auto rect = Get<Rect>(viewport, 0);
    Put(record, 0x200, rect);
    const auto eye = Get<double>(camera, 0);
    std::memset(static_cast<std::byte*>(record) + 0x430, eye < 0 ? 0x10 : 0x20, 0x90);
    if (eye > 0) Put(record, 0x898, Get<std::int32_t>(record, 0x898) | 0x8000);
    if (failure == Failure::BadRecord) Put(record, 0x200, Rect{});
    if (failure == Failure::RecordOverrun)
        *reinterpret_cast<std::byte*>(reinterpret_cast<std::uintptr_t>(record) + 0xA60) = std::byte{};
}

using Plane = std::array<float, 4>;

// Make a world-space plane from the left edge of the frustum the builder actually receives.
bool WithLeftPlane(void* camera, const void* frustum) {
    if (!SetCamera(camera, frustum)) return false;
    const auto position = Get<std::array<double, 3>>(frustum, 0);
    const auto right = Get<std::array<float, 3>>(frustum, 0x18);
    const auto forward = Get<std::array<float, 3>>(frustum, 0x24);
    const auto slope = Get<float>(frustum, 0x50) / Get<float>(frustum, 0x40);
    Plane plane{};
    for (int i = 0; i < 3; ++i) {
        plane[i] = (right[i] - slope * forward[i]) / std::sqrt(1 + slope * slope);
        plane[3] -= static_cast<float>(plane[i] * position[i]);
    }
    Put(camera, 0x80, plane);
    return true;
}

constexpr EyeRecordBuilders kBuilders{&SetCamera, &MakeRecord};

struct Source {
    std::int32_t count = 1, size = 1;
    const void* record;
    std::int32_t flags = 0x71, reserved = 0;
};

ViewFrustum Frustum(double x) {
    return {{x, 20, 50}, {1, 0, 0}, {0, 0, -1}, {0, 1, 0},
            0.2f, 2000.0f, 0.18f, -0.16f, -0.21f, 0.24f, 0};
}

struct Fixture {
    EyeRecord input;
    Source set{1, 1, input.bytes.data()};
    ViewFrustum left = Frustum(-0.032);
    ViewFrustum right = Frustum(0.032);

    Fixture() {
        input.bytes.fill(std::byte{0x5A});
        Put(input.bytes.data(), 0x898, std::int32_t{0x1234});
        Put(input.bytes.data(), 0x89C, std::int32_t{0});
        Put(input.bytes.data(), 0x200, Rect{17, 40, 1321, 810});
        set_calls = record_calls = 0;
        failure = Failure::None;
    }

    std::optional<EyeRecords> Build(EyeRecordBuilders builders = kBuilders) const {
        return BuildEyeRecords(&set, left, right, builders);
    }
};

void Eyes() {
    Fixture source;
    const auto before = source.input.bytes;
    auto pair = source.Build();
    Check(pair.has_value() && set_calls == 2 && record_calls == 2, "call both native builders for each local eye");
    Check(pair->flags == 0x9234, "collect flags from both local records");
    const auto outgoing = pair->SourceSet();
    Check(outgoing.count == 2 && outgoing.size == 2 && outgoing.records == pair->records.data() &&
          outgoing.flags == pair->flags && outgoing.padding == 0,
          "only the outgoing native header refers to the private pair");
    Check(&pair->right() == &pair->records[0] && &pair->left() == &pair->records[1], "the right tile is drawn first");
    const std::array<Rect, 2> viewports{{{17, 40, 1321, 810}, {17, 40, 665, 810}}};
    std::array<ViewFrustum, 2> frusta{source.right, source.left};
    frusta[0].left = pair->right().bytes.empty() ? 0 : ReadProducedCamera(pair->right().bytes.data())->camera.frustum.left;
    for (const float pixel : {665.f, 800.f, 1321.f}) {
        const float tile = source.right.left + (pixel - 665) / 656 * (source.right.right - source.right.left);
        const float whole = frusta[0].left + (pixel - 17) / 1304 * (frusta[0].right - frusta[0].left);
        Check(std::abs(tile - whole) < 1e-5f, "every pixel of the right tile keeps its ray in the wide view");
    }
    for (std::size_t i = 0; i < 2; ++i) {
        const auto& eye = pair->records[i].bytes;
        const auto read = ReadProducedCamera(eye.data());
        Check(read && read->viewport == viewports[i] && Get<Rect>(eye.data(), 0x210) == viewports[i],
              "the first eye covers the target, the second its own tile, with identical local history");
        Check(read->camera.frustum == frusta[i] && read->camera.plane_count == 6 &&
              std::abs(read->camera.camera_to_projected[8] - frusta[i].position[0]) < 0.001,
              "the per-eye frustum, culling planes and projection came from its builders");
        Check(Get<std::int32_t>(eye.data(), 0x89C) == static_cast<std::int32_t>(i) &&
              Get<std::uint64_t>(eye.data(), 0x18) == 0 && eye[0xA59] == before[0xA59] &&
              Get<std::uint32_t>(eye.data(), 0x20 + 0x3C) == Get<std::uint32_t>(before.data(), 0x20 + 0x3C),
              "index only this eye, clear its size override and copy unrelated bytes");
        Check(std::equal(eye.begin() + 0x430, eye.begin() + 0x4C0, eye.begin() + 0x4C0) &&
              eye[0x4C0] == (i == 0 ? std::byte{0x20} : std::byte{0x10}),
              "each eye's previous snapshot is seeded with its own camera");
    }
    Check(source.input.bytes == before && source.set.flags == 0x71, "the live source and set are untouched");
    EyeRecords earlier = *pair;
    for (std::size_t i = 0; i < 2; ++i)
        std::memset(earlier.records[i].bytes.data() + 0x430, i == 0 ? 0x31 : 0x32, 0x90);
    const auto moved = BuildEyeRecords(&source.set, source.left, source.right, kBuilders, EyeProjection::PreserveFrusta, &earlier);
    Check(moved && moved->records[0].bytes[0x4C0] == std::byte{0x31} && moved->records[0].bytes[0x54F] == std::byte{0x31} &&
          moved->records[1].bytes[0x4C0] == std::byte{0x32} && moved->records[0].bytes[0x430] == std::byte{0x20},
          "each eye remembers its own camera of the frame before");
    Put(earlier.records[0].bytes.data(), 0x200, Rect{17, 40, 1201, 740});
    Put(earlier.records[1].bytes.data(), 0x200, Rect{17, 40, 609, 740});
    const auto grown = BuildEyeRecords(&source.set, source.left, source.right, kBuilders, EyeProjection::PreserveFrusta, &earlier);
    for (std::size_t i = 0; i < 2; ++i)
        Check(grown && Get<Rect>(grown->records[i].bytes.data(), 0x200) == viewports[i] &&
              Get<Rect>(grown->records[i].bytes.data(), 0x210) == Rect{17, 40, i ? 609 : 1201, 740}, "and the part of the targets it was drawn into");
    const auto head = Frustum(0.0);
    const auto coincident = BuildEyeRecords(&source.set, head, head, kBuilders, EyeProjection::PreserveFrusta, &earlier);
    Check(coincident && coincident->SourceSet().count == 2, "coincident cameras retain both native records");
    for (std::size_t i = 0; i < 2; ++i) {
        const auto& eye = coincident->records[i].bytes;
        const auto read = ReadProducedCamera(eye.data());
        Check(read && read->camera.frustum.position == head.position && read->viewport == viewports[i] &&
              Get<std::int32_t>(eye.data(), 0x89C) == static_cast<std::int32_t>(i) &&
              std::equal(earlier.records[i].bytes.begin() + 0x430, earlier.records[i].bytes.begin() + 0x4C0, eye.begin() + 0x4C0),
              "coincident positions preserve native indices, tiles and previous cameras");
    }
    pair->records[0].bytes[0xA59] = std::byte{};
    Check(pair->records[1].bytes[0xA59] == before[0xA59] && source.input.bytes == before,
          "changing the first returned record does not contaminate the other record or source");
    const auto second = source.Build();
    Check(second && second->records[0].bytes[0xA59] == before[0xA59] &&
          pair->records[0].bytes[0xA59] == std::byte{}, "later builds do not reuse returned storage");
}

void OwnedCopies() {
    Fixture source;
    const auto pair = source.Build();
    Check(pair.has_value(), "private camera fixture");
    for (const auto& eye : pair->records) {
        const auto bytes = std::span<const std::byte>(eye.bytes);
        const auto record = ProducedFromCopy(bytes);
        const auto full = ReadProducedCamera(eye.bytes.data());
        Check(record && full && record->camera == full->camera && record->viewport == full->viewport,
              "a complete private record uses the existing camera and viewport layout");
        const auto camera = CameraFromCopy(bytes.subspan(0x20, 0x1E0));
        Check(camera && *camera == full->camera && ProducedFromCopy(bytes.first(0x210)),
              "the last byte of a private snapshot is sufficient");
        Check(!CameraFromCopy(bytes.subspan(0x20, 0x1DF)) && !ProducedFromCopy(bytes.first(0x20F)) &&
                  !CameraFromCopy({}) && !ProducedFromCopy({}), "partial snapshots are not cameras");
        const auto before = eye.bytes;
        auto changed = eye.bytes;
        Put(changed.data(), 0x20 + 0xC0, std::int32_t{7});
        const auto invalid = ProducedFromCopy(changed);
        Check(invalid && invalid->camera.plane_count == 7 && invalid->camera.planes == std::array<float, 24>{} &&
                  invalid->camera != *camera && eye.bytes == before, "do not normalize malformed camera fields or write through");
    }
}

void FitSideBySide() {
    Fixture source;
    const auto pair = BuildEyeRecords(&source.set, source.left, source.right, kBuilders, EyeProjection::FitSideBySide);
    Check(pair.has_value(), "both fitted eye records build");
    constexpr double source_width = 1304;
    constexpr std::array<double, 2> eye_widths{656, 648}, view_widths{1304, 648};
    const std::array views{source.right, source.left};
    for (std::size_t i = 0; i < views.size(); ++i) {
        const auto record = ReadProducedCamera(pair->records[i].bytes.data());
        Check(record && record->viewport[2] - record->viewport[0] == view_widths[i], "the first eye covers the target, the second its tile");
        const auto& view = record->camera.frustum;
        const auto& original = views[i];
        const double half_width = (original.right - original.left) * eye_widths[i] / source_width / 2;
        const double left = half_width - 2 * half_width * view_widths[i] / eye_widths[i];
        Check(std::abs(view.right - half_width) < 1e-6 && std::abs(view.left - left) < 1e-6,
              "fit the horizontal extent to the tile and keep its optical axis centered");
        Check(view.top == original.top && view.bottom == original.bottom && view.near_plane == original.near_plane &&
              view.far_plane == original.far_plane && view.position == original.position &&
              view.axis_right == original.axis_right && view.axis_forward == original.axis_forward &&
              view.axis_up == original.axis_up, "retain vertical FOV, clip depths, eye positions and parallel axes");
    }
}

void FirstBeforeThePair() {
    Fixture source;
    constexpr std::array<std::int32_t, 2> kSize{3584, 1008};
    Put(source.input.bytes.data(), 0x18, kSize);
    auto pair = source.Build();
    // The game divides by the size of the record that it is given. In a pair the size is 0, and the game takes the viewport for it.
    const auto same = [&](const std::optional<EyeRecord>& own, EyeRecord eye) {
        Put(eye.bytes.data(), 0x18, kSize);
        return own && own->bytes == eye.bytes;
    };
    Check(pair && same(BuildFirstRecord(&source.input, {source.right, false}, kBuilders), pair->right()),
          "the first eye is the same record before the pair exists, with the size that the game draws at");
    pair->LeftAlone();
    Check(same(BuildFirstRecord(&source.input, {source.left, true}, kBuilders), pair->left()), "and so is the left tile alone");
    Put(source.input.bytes.data(), 0x89C, std::int32_t{1});
    Check(!BuildFirstRecord(&source.input, {source.right, false}, kBuilders) && !BuildFirstRecord(nullptr, {source.right, false}, kBuilders) &&
          !BuildFirstRecord(&source.input, {source.right, false}, {}), "only from the game's one view");
}

// Alone, an eye may be wider than its tile: the same view on more pixels, and whoever halves the pair's size finds them.
void AnEyeAloneMayBeWider() {
    Fixture source;
    Put(source.input.bytes.data(), 0x200, Rect{0, 0, 3584, 2016});
    const auto usual = source.Build();
    const auto wide = BuildEyeRecords(&source.set, source.left, source.left, kBuilders, EyeProjection::PreserveFrusta, nullptr, 2240);
    Check(usual && wide, "both are built");
    const auto left = ReadProducedCamera(wide->left().bytes.data()), right = ReadProducedCamera(wide->right().bytes.data()), was = ReadProducedCamera(usual->left().bytes.data());
    Check(left && right && was && left->viewport[0] == 0 && left->viewport[2] == 2240 && right->viewport[0] == 0 && right->viewport[2] == 4480 &&
          left->viewport[3] == was->viewport[3] && right->viewport[3] == was->viewport[3], "the eye has its width, and the pair twice that");
    Check(left->camera.frustum.left == was->camera.frustum.left && left->camera.frustum.right == was->camera.frustum.right &&
          left->camera.camera_to_projected == was->camera.camera_to_projected, "it sees no more and no less");
    const auto last = BuildEyeRecords(&source.set, source.left, source.left, kBuilders, EyeProjection::PreserveFrusta, &*wide, 2240);
    auto first = BuildFirstRecord(&source.input, {source.left, true, 2240}, kBuilders);
    Check(last && first && Get<std::array<std::int32_t, 4>>(first->bytes.data(), 0x200) == left->viewport, "what is lent before the pair has the same width");
    const auto pair = BuildFirstRecord(&source.input, {source.right, false, 2240}, kBuilders);
    Check(pair && Get<std::array<std::int32_t, 4>>(pair->bytes.data(), 0x200) == ReadProducedCamera(usual->right().bytes.data())->viewport, "of a pair with both eyes nothing is wider");
}

void GameKeepsWhatTheEyesSee() {
    Fixture source;
    const auto pair = source.Build();
    Check(pair.has_value(), "a pair to take the planes from");
    auto eye = pair->right();
    for (std::size_t i = 0; i < 0x64; ++i) eye.bytes[0x80 + i] = std::byte{static_cast<unsigned char>(i + 1)};
    const auto before = source.input.bytes;
    Check(LendPlanes(&source.set, eye), "the game's own view takes them");
    for (std::size_t i = 0; i < before.size(); ++i) {
        const bool planes = i >= 0x80 && i < 0xE4;
        Check(source.input.bytes[i] == (planes ? eye.bytes[i] : before[i]), "the planes and their number, and nothing else");
    }
    source.set.count = 2;
    Check(!LendPlanes(&source.set, eye) && !LendPlanes(nullptr, eye), "not a set with more views, nor none");
}

void StereoCull() {
    constexpr EyeRecordBuilders builders{&WithLeftPlane, &MakeRecord};
    Fixture source;
    Put(source.input.bytes.data(), 0x200, Rect{0, 0, 1840, 1040});
    source.left = {{-2500, -875, 132}, {0,-1,0}, {1,0,0}, {0,0,1}, .05f, 10000, .071f,-.071f,-.069f,.048f,0};
    source.right = source.left;
    source.right.position[1] -= .063;
    source.right.left = -.048f;
    source.right.right = .069f;
    const auto pair = source.Build(builders);
    Check(pair && set_calls == 2 && record_calls == 2, "culling needs no extra native camera");
    const auto& wide = pair->right().bytes;
    const auto plane = Get<Plane>(wide.data(), 0xA0);
    const auto distance = [&](double x, double y) { return plane[0]*x + plane[1]*y + plane[3]; };
    Check(distance(-2490, -855) < 0, "a point two tangents left of centre is outside stereo culling");
    Check(distance(-2490, -860.8) > 0, "leave a guard outside the leftmost visible ray");
    Check(std::abs(Get<float>(wide.data(), 0x70) + .165f) < 1.e-5f, "the full-width projection stays wide");
    for (const auto& eye : {source.left, source.right}) {
        for (const auto depth : {eye.near_plane, 1.f, 100.f, eye.far_plane}) {
            for (const auto edge : {eye.left, eye.right}) {
                Check(distance(eye.position[0] + depth, eye.position[1] - depth * edge / eye.near_plane) > 0,
                      "both eyes retain their entire visible field from the near to the far plane");
            }
        }
    }
    Check(LendPlanes(&source.set, pair->right()) && Get<Plane>(source.input.bytes.data(), 0xA0) == plane,
          "the terrain selection receives the same conservative boundary");
}

void FailsClosed() {
    Fixture state;
    Check(!state.Build({nullptr, &MakeRecord}) && !state.Build({&SetCamera, nullptr}),
          "both validated builder addresses are required");
    Check(!BuildEyeRecords(nullptr, state.left, state.right, kBuilders), "reject a missing source set");
    state.set.count = 2;
    Check(!state.Build(), "reject native multi-view input");
    state.set.count = 1;
    state.set.size = 0;
    Check(!state.Build(), "reject a count greater than the native set capacity");
    state.set.size = 1;
    const auto record = state.set.record;
    state.set.record = reinterpret_cast<const void*>(1);
    Check(!state.Build(), "reject unreadable source record memory");
    state.set.record = record;
    Put(state.input.bytes.data(), 0x89C, std::int32_t{1});
    Check(!state.Build(), "reject a single secondary view");
    Put(state.input.bytes.data(), 0x89C, std::int32_t{0});
    Put(state.input.bytes.data(), 0x200, Rect{0, 0, 128, 720});
    Check(!state.Build(), "reject a viewport whose aligned half is too small");
    Put(state.input.bytes.data(), 0x200, Rect{INT32_MIN, 0, INT32_MAX, 720});
    Check(!state.Build(), "reject a viewport with overflowing width");
    Put(state.input.bytes.data(), 0x200, Rect{0, 0, 960, 0});
    Check(!state.Build(), "reject an empty viewport height");
    Put(state.input.bytes.data(), 0x200, Rect{0, 0, 960, 720});
    state.right.right = std::numeric_limits<float>::infinity();
    Check(!state.Build() && set_calls == 0 && record_calls == 0, "reject non-finite frusta before calling a builder");
    state.right = Frustum(0.032);
    state.right.axis_up = {0, -1, 0};
    Check(!state.Build() && set_calls == 0 && record_calls == 0, "reject a reflected basis before calling a builder");

    state.right = Frustum(0.032);
    const auto before = state.input.bytes;
    for (const auto injection : {Failure::SetFirst, Failure::SetSecond, Failure::RecordFault, Failure::BadRecord,
                                 Failure::BadPlaneCount, Failure::StateOverrun, Failure::RecordOverrun}) {
        set_calls = record_calls = 0;
        failure = injection;
        Check(!state.Build() && state.input.bytes == before, "a failed builder exposes no half-built pair and never modifies the source");
        if (injection == Failure::SetFirst || injection == Failure::BadPlaneCount || injection == Failure::StateOverrun)
            Check(set_calls == 1 && record_calls == 0, "a malformed camera never reaches the record builder");
    }
}
}  // namespace

int main() {
    Eyes();
    OwnedCopies();
    FitSideBySide();
    FirstBeforeThePair();
    AnEyeAloneMayBeWider();
    GameKeepsWhatTheEyesSee();
    StereoCull();
    FailsClosed();
}
