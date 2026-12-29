// SPDX-License-Identifier: GPL-3.0-only
#include "decima/sun_shadows.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

#include "decima/memory.h"
#include "decima/view_match.h"

namespace decima::sun {
namespace {

// DS2 1.10.89.0. See the hook map for the two callers with per-eye records.
constexpr std::size_t kCache = 0x988, kCacheMatrices = 0x800, kCounts = 0x430;
constexpr std::size_t kEyeStride = 0x1240, kTexture = 0x570, kReceiver = 0x7E0;
constexpr std::size_t kBindings = 0x2548, kInputs = 0x25C0, kEnd = kInputs + 2 * sizeof(Input);
static_assert(kReceiver + sizeof(EyeRecord) == kEyeStride && kEnd == 0x41A0);
using Matrix = std::array<float, 16>;
using Cascades = std::array<Matrix, 7>;
using Translation = std::array<float, 3>;
using Counts = std::array<std::int32_t, 2>;
constexpr Matrix kClipToTexture{.5f, 0, 0, 0, 0, -.5f, 0, 0, 0, 0, 1, 0, .5f, .5f, 0, 1};

struct Camera {
    std::uint32_t frame;
    std::uintptr_t cache;  // equality only after Observe
    ViewFrustum frustum;
    bool operator==(const Camera&) const = default;
};

// The main producer stamps the frame before building the record. The caller adds
// its cache later. Never dereference a pointer kept from a producer callback.
struct Selection {
    std::uintptr_t address;
    std::uint32_t frame;
    ViewFrustum centre;
    float top, bottom;
};

constexpr std::size_t kFrustum = 0x20, kTop = kFrustum + 0x48, kBottom = kFrustum + 0x4C;
constexpr std::size_t kMainCache = 0xA470 - 0x60;
Selection g_selection{};

struct Source {
    std::int32_t views;  // of the job that lights it. 1: a single eye, which both places below hold
    std::array<Camera, 2> eyes;
    std::array<float, 2> x;
    Counts counts;
    Cascades cascades;
    std::array<std::array<Translation, 7>, 2> corrected;
};

// The renderer may already be preparing the next pair while the previous one lights the road.
std::mutex g_lock;
std::array<Source, 3> g_recent{};
std::size_t g_next = 0;
std::atomic<bool> g_listening{false};

template<class T>
T Field(const auto& record, std::size_t at) noexcept {
    T value;
    std::memcpy(&value, record.bytes.data() + at, sizeof value);
    return value;
}

bool Identify(const EyeRecord& record, int index, Camera& camera, int expected_flags = 1) noexcept {
    const auto view = ProducedFromCopy(record.bytes);
    if (!view || view->camera.frustum.projection_mode != 0 || Field<int>(record, 0x898) != expected_flags ||
        Field<int>(record, 0x89C) != index) return false;
    camera = {Field<std::uint32_t>(record, 0), Field<std::uintptr_t>(record, kCache), view->camera.frustum};
    return camera.frame && camera.cache;
}

bool EyeOffset(const Camera& source, const Camera& eye, float& x) noexcept {
    const auto& a = source.frustum;
    const auto& b = eye.frustum;
    if (source.frame != eye.frame || source.cache != eye.cache || a.axis_right != b.axis_right ||
        a.axis_forward != b.axis_forward || a.axis_up != b.axis_up) return false;
    double norm = 0, offset = 0;
    for (int i = 0; i != 3; ++i) {
        norm += a.axis_right[i] * a.axis_right[i];
        offset += (b.position[i] - a.position[i]) * a.axis_right[i];
    }
    if (!(std::abs(norm - 1) < .001 && std::abs(offset) < .1)) return false;
    x = static_cast<float>(offset / norm);
    for (int i = 0; i != 3; ++i)
        if (!(std::abs((b.position[i] - a.position[i]) - x * a.axis_right[i]) < 1.e-6)) return false;
    return true;
}

bool Orthographic(const Matrix& m) noexcept {
    for (float f : m) if (!std::isfinite(f)) return false;
    if (m[3] || m[7] || m[11] || m[15] != 1) return false;
    // Three independent scaled axes. Reject perspective, singular and sheared transforms.
    const auto dot = [&](int i, int j) {
        return static_cast<double>(m[i]) * m[j] + static_cast<double>(m[i+4]) * m[j+4] +
               static_cast<double>(m[i+8]) * m[j+8];
    };
    for (int i = 0; i < 3; ++i) {
        const int j = (i + 1) % 3;
        if (!(dot(i, j) * dot(i, j) < .000001 * dot(i, i) * dot(j, j))) return false;
    }
    return true;
}

bool Prepare(Source& out, std::size_t n) noexcept {
    // Prepare both eyes together. If either translation overflows or rounds away, use neither.
    for (std::size_t i = 0; i < n; ++i) {
        const auto& matrix = out.cascades[i];
        if (!Orthographic(matrix)) return false;
        for (int eye = 0; eye < 2; ++eye) {
            bool changed = false;
            for (int j = 0; j < 3; ++j) {
                const float translated = matrix[12 + j] + out.x[eye] * matrix[j];
                if (!std::isfinite(translated)) return false;
                if (translated != matrix[12 + j]) changed = true;
                out.corrected[eye][i][j] = translated;
            }
            if (!changed) return false;
        }
    }
    return true;
}

bool Capture(const EyeRecord& original, const EyeRecords& pair, Source& out) noexcept {
    Camera centre;
    if (pair.flags != 1 || !Identify(original, 0, centre) || centre.cache > UINTPTR_MAX - 0xCB0) return false;
    for (int i = 0; i < 2; ++i)
        if (!Identify(pair.records[i], i, out.eyes[i]) || !EyeOffset(centre, out.eyes[i], out.x[i])) return false;
    // Of one eye alone both records are its own, and the game gets the second one (EyeRecords::LeftAlone).
    if (out.x[0] == out.x[1]) {
        out.views = 1;
        out.eyes[0] = out.eyes[1];
    } else {
        out.views = 2;
        if (!(out.x[0] > 0 && out.x[1] < 0 && std::abs(out.x[0] + out.x[1]) < 1.e-6f)) return false;
    }

    std::array<std::int32_t, 3> header;
    if (!ReadMemory(centre.cache, header) || !header[0] || header[1] < 0 || header[1] > 4 ||
        header[2] < 0 || header[2] > 3 || header[1] + header[2] == 0) return false;
    out.counts = {header[1], header[2]};
    const auto n = static_cast<std::size_t>(header[1] + header[2]);
    if (!ReadMemory(centre.cache + kCacheMatrices, out.cascades.data(), n * sizeof(Matrix))) return false;
    return Prepare(out, n);
}

struct Job {
    std::int32_t views;
    std::array<Camera, 2> eyes;
    Counts counts;
    Cascades matrices;
};

// RDX, R8 and the ninth argument must identify one slot of the same job, of two views or of one eye alone. The unrelated
// call that supplies a texture transform on its stack has no such layout. Of a single view the second slot is an older frame's.
struct Snapshot {
    std::array<std::byte, kEnd> bytes;
};

bool ReadJob(std::uintptr_t base, std::size_t eye, Job& job, Snapshot& snapshot) noexcept {
    using Bindings = std::array<std::uintptr_t, 2>;
    const Bindings expected{base + kInputs, base + kInputs + sizeof(Input)};
    std::int32_t count;
    Bindings slots;
    // Reject other jobs before reading the full range. Then check both eyes against
    // one guarded copy, including the header, without following a borrowed pointer.
    const auto bound = [&](const Bindings& are) { return are[0] == expected[0] && (count == 1 || are[1] == expected[1]); };
    if (!ReadMemory(base, count) || !(count == 2 || (count == 1 && eye == 0)) || !ReadMemory(base + kBindings, slots) || !bound(slots) ||
        !ReadMemory(base, snapshot) || Field<std::int32_t>(snapshot, 0) != count || !bound(Field<Bindings>(snapshot, kBindings))) return false;
    for (int i = 0; i < count; ++i) {
        const auto slot = i * kEyeStride;
        // The lighting builder replaces view flag 1 with draw mask 4 in its private record.
        if (Field<Matrix>(snapshot, slot + kTexture) != kClipToTexture ||
            !Identify(Field<EyeRecord>(snapshot, slot + kReceiver), i, job.eyes[i], 4)) return false;
    }
    job.views = count;
    if (count == 1) job.eyes[1] = job.eyes[0];
    const auto other = kInputs + (count - 1 - eye) * sizeof(Input);
    job.counts = Field<Counts>(snapshot, other + kCounts);
    job.matrices = Field<Cascades>(snapshot, other);
    return true;
}

}  // namespace

void Listen(bool enabled) noexcept { g_listening = enabled; }
bool Listening() noexcept { return g_listening.load(); }

void Track(const void* record, const ViewFrustum& centre, const std::array<core::Frustum, 2>& fields) noexcept {
    const auto address = reinterpret_cast<std::uintptr_t>(record);
    Selection next{address, 0, centre, centre.top, centre.bottom};
    bool valid = address && address <= UINTPTR_MAX - kMainCache && ValidPerspective(centre) &&
                 centre.top > 0 && centre.bottom < 0;
    for (const auto& f : fields) {
        valid = valid && f.up > 0 && f.down < 0 && f.left < 0 && f.right > 0 &&
                std::isfinite(f.right - f.left) && std::isfinite(f.up - f.down);
        next.top = std::max(next.top, f.up * centre.near_plane);
        next.bottom = std::min(next.bottom, f.down * centre.near_plane);
    }
    if (!valid || !std::isfinite(next.top - next.bottom) || (next.top == centre.top && next.bottom == centre.bottom) ||
        !ReadMemory(address, next.frame)) next = {};
    const std::lock_guard guard(g_lock);
    g_selection = next;
}

const void* Select(const void* record, const void* frustum, const void* cache, EyeRecord& copy) noexcept {
    const auto address = reinterpret_cast<std::uintptr_t>(record);
    if (!address || address > UINTPTR_MAX - kMainCache || reinterpret_cast<std::uintptr_t>(frustum) != address + kFrustum ||
        reinterpret_cast<std::uintptr_t>(cache) != address + kMainCache) return nullptr;
    Selection expected;
    {
        const std::lock_guard guard(g_lock);
        if (!g_selection.frame || g_selection.address != address) return nullptr;
        expected = g_selection;
    }
    const auto destination = reinterpret_cast<std::uintptr_t>(&copy);
    if (destination < address ? address - destination < sizeof(copy) : destination - address < kMainCache + 0xCB0)
        return nullptr;
    Camera camera;
    if (!ReadMemory(address, copy) || !Identify(copy, 0, camera) || camera.cache != address + kMainCache ||
        camera.frame != expected.frame || camera.frustum != expected.centre) return nullptr;
    // The selector rebuilds its own planes from this argument. Both rendered eyes
    // and the central camera retain their own lenses and poses.
    std::memcpy(copy.bytes.data() + kTop, &expected.top, sizeof(float));
    std::memcpy(copy.bytes.data() + kBottom, &expected.bottom, sizeof(float));
    return copy.bytes.data() + kFrustum;
}

void Reset() noexcept {
    const std::lock_guard guard(g_lock);
    g_selection = {};
    g_recent = {};
    g_next = 0;
}

void Observe(const EyeRecord& original, const EyeRecords& pair) noexcept {
    Source seen{};
    const bool valid = Capture(original, pair, seen);
    const std::lock_guard guard(g_lock);
    for (auto& saved : g_recent)
        if (saved.eyes[0].frame == Field<std::uint32_t>(original, 0)) saved = {};
    if (valid) g_recent[g_next++ % g_recent.size()] = seen;
}

bool ForEye(const void* samples, const void* texture_transform, const void* receiver, Input& copy) noexcept {
    const auto sample = reinterpret_cast<std::uintptr_t>(samples);
    const auto texture = reinterpret_cast<std::uintptr_t>(texture_transform);
    const auto record = reinterpret_cast<std::uintptr_t>(receiver);
    const auto destination = reinterpret_cast<std::uintptr_t>(&copy);
    const std::size_t eye = sample - texture == kInputs - kTexture ? 0 : 1;
    if (sample <= kInputs + eye * sizeof(Input)) return false;
    const auto base = sample - kInputs - eye * sizeof(Input);
    if (base > UINTPTR_MAX - kEnd || texture != base + eye * kEyeStride + kTexture ||
        record != base + eye * kEyeStride + kReceiver ||
        (destination < base ? base - destination < sizeof(Input) : destination - base < kEnd)) return false;
    Job job;
    Snapshot snapshot;
    if (!ReadJob(base, eye, job, snapshot)) return false;
    Source source;
    {
        const std::lock_guard guard(g_lock);
        const Source* found = nullptr;
        for (const auto& recent : g_recent) {
            if (job.views == recent.views && job.eyes == recent.eyes) {
                found = &recent;
                break;
            }
        }
        if (!found) return false;
        source = *found;
    }
    const auto current = kInputs + eye * sizeof(Input);
    const auto* input = snapshot.bytes.data() + current;
    if (job.counts != source.counts || Field<Counts>(snapshot, current + kCounts) != source.counts) return false;
    const auto n = static_cast<std::size_t>(source.counts[0] + source.counts[1]);
    const auto bytes = n * sizeof(Matrix);
    if (std::memcmp(input, job.matrices.data(), bytes)) return false;
    if (std::memcmp(input, source.cascades.data(), bytes)) {
        // Lighting can rebuild the cascades after the game camera was sampled. Both eyes must
        // still receive exactly the same transforms. Reject partial or translation-only changes.
        for (std::size_t i = 0; i < n; ++i) {
            if (!std::memcmp(source.cascades[i].data(), job.matrices[i].data(), 12 * sizeof(float))) return false;
        }
        source.cascades = job.matrices;
        if (!Prepare(source, n)) return false;
    }
    std::memcpy(copy.bytes.data(), input, sizeof(Input));
    // Translate along local right before the native axis conversion, depth remap and atlas packing.
    for (std::size_t i = 0; i < n; ++i) {
        const auto& translation = source.corrected[eye][i];
        std::memcpy(copy.bytes.data() + i * sizeof(Matrix) + 12 * sizeof(float), translation.data(), 3 * sizeof(float));
    }
    return true;
}

}  // namespace decima::sun
