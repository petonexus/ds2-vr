// SPDX-License-Identifier: GPL-3.0-only
#include "decima/water_surface.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

#include "decima/memory.h"
#include "decima/view_match.h"

namespace decima::water {
namespace {

// DS2 1.10.89.0. See WaveParticleSurfacePrepare and WaterPatchPlanes in the hook map.
// The main record is owner+0x60 and its own cache lives at owner+0xA470.
constexpr std::size_t kJobSource = 0x328, kFrustum = 0x20, kExtents = 0x48;
constexpr std::size_t kFlags = 0x898, kIndex = 0x89C, kCache = 0x988, kMainCache = 0xA470 - 0x60;

struct Aperture {
    std::uintptr_t record{};
    std::uint32_t stamp{};
    ViewFrustum centre{};
    std::array<float, 4> extents{};
};

std::mutex g_lock;
Aperture g_view;
thread_local Surface* g_current{};

template<class T>
T Field(const EyeRecord& record, std::size_t at) noexcept {
    T out;
    std::memcpy(&out, record.bytes.data() + at, sizeof out);
    return out;
}

}  // namespace

void Track(const void* record, const ViewFrustum& centre, const std::array<core::Frustum, 2>& fields,
           float separation) noexcept {
    const auto address = reinterpret_cast<std::uintptr_t>(record);
    Aperture next{address, 0, centre, {centre.top, centre.bottom, centre.left, centre.right}};
    const float n = centre.near_plane;
    bool valid = address && address <= UINTPTR_MAX - kMainCache && ValidPerspective(centre) &&
                 centre.top > 0 && centre.bottom < 0 &&
                 centre.left < 0 && centre.right > 0 && separation >= 0 && separation < .2f;
    // The lateral displacement subtends its greatest angle at the shared near plane.
    // The other side must still include the limiting directions at infinity.
    const float half = separation == 0 ? 0 : (std::max)(separation, 1.e-4f) / 2;
    auto& [top, bottom, left, right] = next.extents;
    for (unsigned i = 0; i < 2; ++i) {
        const auto& f = fields[i];
        valid = valid && f.left < 0 && f.right > 0 && f.down < 0 && f.up > 0 &&
                std::isfinite(f.right - f.left) && std::isfinite(f.up - f.down);
        top = (std::max)(top, n * f.up);
        bottom = (std::min)(bottom, n * f.down);
        left = (std::min)(left, n * f.left - (i == 0 ? half : 0));
        right = (std::max)(right, n * f.right + (i == 1 ? half : 0));
    }
    if (!valid || !std::isfinite(top - bottom) || !std::isfinite(right - left) || !ReadMemory(address, next.stamp))
        next = {};
    const std::lock_guard lock(g_lock);
    g_view = next;
}

void Reset() noexcept {
    const std::lock_guard lock(g_lock);
    g_view = {};
}

Surface::Surface(const void* job) noexcept : previous_(g_current) {
    // A nested native invocation must hide the previous scope even if its own guards fail.
    g_current = this;
    if (!job) {
        reason_ = Reason::Source;
        return;
    }
    Aperture expected;
    {
        const std::lock_guard lock(g_lock);
        expected = g_view;
    }
    if (!expected.stamp) return;
    reason_ = Reason::Source;
    const auto worker = reinterpret_cast<std::uintptr_t>(job);
    std::uintptr_t set{};
    EyeSourceSet source{};
    if (worker > UINTPTR_MAX - kJobSource || !ReadMemory(worker + kJobSource, set) ||
        !ReadMemory(set, source) || source.count != 1 || source.size != 1 || source.flags != 1) return;
    reason_ = Reason::Record;
    const auto address = reinterpret_cast<std::uintptr_t>(source.records);
    if (address != expected.record) return;
    EyeRecord copy;
    if (!ReadMemory(address, copy)) return;
    reason_ = Reason::Stamp;
    if (Field<std::uint32_t>(copy, 0) != expected.stamp) return;
    reason_ = Reason::Camera;
    if (Field<int>(copy, kFlags) != 1 || Field<int>(copy, kIndex) != 0 ||
        Field<std::uintptr_t>(copy, kCache) != address + kMainCache) return;
    const auto found = ProducedFromCopy(copy.bytes);
    if (!found || found->camera.frustum != expected.centre) return;
    const auto& c = expected.centre;
    reason_ = Reason::Covered;
    if (expected.extents == std::array{c.top, c.bottom, c.left, c.right}) return;
    std::memcpy(private_.data(), copy.bytes.data() + kFrustum, private_.size());
    std::memcpy(private_.data() + kExtents, expected.extents.data(), sizeof expected.extents);
    source_ = reinterpret_cast<const void*>(address + kFrustum);
    reason_ = Reason::Matched;
}

Surface::~Surface() {
    g_current = previous_;
}

const void* Surface::Frustum(const void* source) noexcept {
    if (!g_current) return source;
    if (source && g_current->source_ == source) {
        ++g_current->applied_;
        return g_current->private_.data();
    }
    ++g_current->other_;
    return source;
}

}  // namespace decima::water
