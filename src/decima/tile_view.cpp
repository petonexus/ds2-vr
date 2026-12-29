#include "decima/tile_view.h"

#include "decima/eye_records.h"

#include <windows.h>

#include <cmath>
#include <cstring>
#include <mutex>

namespace decima::tiles {
namespace {

using Rect = std::array<std::int32_t, 4>;  // x0, y0, x1, y1

constexpr std::size_t kViewport = 0x200, kScissor = 0x2E0;                          // of a context, and of a record
constexpr std::size_t kFrustumLeft = 0x70, kFrustumRight = 0x74, kViewIndex = 0x89C;  // of a record
constexpr std::size_t kTargetSize = 0x10D0;   // of a context: width and height, after the rectangle at +0x10C0
constexpr std::size_t kTextureSize = 0x2C;    // of a texture: width in bits 0 to 13, height in bits 15 to 28
constexpr std::size_t kToneMapTransform = 0x30;
constexpr std::size_t kWorld = 0x6F366C0, kFogOn[]{0xA1A1E50, 0xA1A1F48};  // of the executable
constexpr std::size_t kRenderer = 0xA8, kRendererImplementation = 0x10, kFogInRenderer = 0x119A0;

bool Read(const void* from, std::size_t offset, void* to, std::size_t size) noexcept {
    SIZE_T read = 0;
    return from && ReadProcessMemory(GetCurrentProcess(), static_cast<const std::byte*>(from) + offset, to, size, &read) &&
           read == size;
}

// ViewContextFromRecord and the two upload calls own these arguments until they return.
// Keep the fault boundary around exact field copies, outside the cache lock. Followed
// pointers, e.g. from the renderer to its textures, still require Read.
bool Argument(const void* base, std::size_t offset, void* out, std::size_t bytes) noexcept {
    const auto start = reinterpret_cast<std::uintptr_t>(base);
    const auto to = reinterpret_cast<std::uintptr_t>(out);
    if (!start || start > UINTPTR_MAX - offset) return false;
    const auto from = start + offset;
    if (from > UINTPTR_MAX - bytes || (from < to ? to - from : from - to) < bytes) return false;
    __try {
        std::memcpy(out, reinterpret_cast<const void*>(from), bytes);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION || GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR
                    ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

bool Write(void* to, std::size_t offset, const void* from, std::size_t size) noexcept {
    __try {
        if (!to) return false;
        std::memcpy(static_cast<std::byte*>(to) + offset, from, size);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

constexpr std::size_t kPreviousViewport = 0x210;
constexpr int kBloomMargin = 2;  // one half-resolution texel for the filter at the seam

// `before` is the rectangle of the frame before: another size when the drawn part of the targets has just changed.
bool BloomInput(const void* record, EyeRecord& copy, Rect& bounds, Rect& before) noexcept {
    auto* own = copy.bytes.data();
    if (!record || record == own || !Read(record, 0, own, copy.bytes.size())) return false;
    std::memcpy(&bounds, own + kViewport, sizeof bounds);
    std::memcpy(&before, own + kPreviousViewport, sizeof before);
    return !bounds[1] && bounds[2] >= 32 && bounds[3] >= 16 && !before[1] && before[2] >= 32 && before[3] >= 16;
}
}  // namespace

// The game copies this record into its queued bloom passes. Keep current and previous
// rectangles together, or a bright feature loses its history in only one eye.
bool RightBloom(const void* record, EyeRecord& copy) noexcept {
    auto* own = copy.bytes.data();
    Rect bounds, before;
    if (!BloomInput(record, copy, bounds, before) || bounds[0] || before[0] || !HoldToTile(own, own)) return false;
    std::memcpy(&bounds, own + kScissor, sizeof bounds);
    bounds[0] -= kBloomMargin;
    std::memcpy(own + kScissor, &bounds, sizeof bounds);
    std::memcpy(own + kViewport, &bounds, sizeof bounds);
    before[0] = static_cast<std::int32_t>(EyeSplit(before[2])) - kBloomMargin;
    std::memcpy(own + kPreviousViewport, &before, sizeof before);
    return true;
}

// Only the filter needs the margin. The dispatch that captures scene colour must
// clamp at the actual seam so a light in the left eye cannot leak into the right.
bool CaptureTile(const void* record, EyeRecord& copy) noexcept {
    Rect bounds, before;
    if (!BloomInput(record, copy, bounds, before) || !IsFirstEye(copy.bytes.data()) ||
        bounds[0] != EyeSplit(bounds[2]) - kBloomMargin || before[0] != EyeSplit(before[2]) - kBloomMargin) return false;
    bounds[0] += kBloomMargin;
    std::memcpy(copy.bytes.data() + kViewport, &bounds, sizeof bounds);
    return true;
}

bool HoldToTile(void* context, const void* record) noexcept {
    Rect whole, picture;
    float left = 0, right = 0;
    std::int32_t index = -1;
    if (!Argument(record, kViewIndex, &index, sizeof index) || index != 0 || !Argument(record, kFrustumLeft, &left, sizeof left) ||
        !Argument(record, kFrustumRight, &right, sizeof right) || !Argument(record, kViewport, &whole, sizeof whole) ||
        !Argument(context, kViewport, &picture, sizeof picture)) return false;
    // The game's own views look straight ahead. Only the widened first eye reaches this much farther to the left, and a left eye alone.
    if (!(right > 0 && left < -1.5f * right) || IsAlone(record)) return false;
    const std::int64_t width = static_cast<std::int64_t>(whole[2]) - whole[0], shown = static_cast<std::int64_t>(picture[2]) - picture[0];
    if (width <= 0 || shown <= 0) return false;
    picture[0] += static_cast<std::int32_t>(EyeSplit(width) * shown / width);
    return Write(context, kScissor, &picture, sizeof picture);
}

namespace {
using Vec = std::array<float, 4>;
constexpr std::size_t kBlock = 0xC00, kUnjittered = 0x4B0;
constexpr std::size_t kArea = 0x2C0, kOrthogonal = 0x35C, kRay = 0x380;  // in ViewBlock
struct EyeRays {
    std::array<float, 16> view, projection;
    Vec viewport, hpos;
    std::array<float, 2> corrected, centre;
    bool second, shifted, alone;  // an eye alone counts as the second one: it has the left tile
};
static_assert(offsetof(EyeRays, projection) == 0x40 && offsetof(EyeRays, viewport) == 0x80);
// Four contexts per eye. The next frame can already be in preparation while the renderer
// uploads an earlier one. No reference into the renderer survives the context callback.
std::array<EyeRays, 2 * 4 * 3> g_eyes{};
std::size_t g_next = 0;
constexpr std::size_t kFrustum = 0x20;  // of a record: pose, depth range and lens
using Sight = std::array<std::byte, 0x60>;
std::array<Sight, 4> g_alone{};  // of the last eyes drawn alone: the next one is prepared while the last is still drawn
std::size_t g_next_alone = 0;
std::mutex g_lock;

// Read the same fields when the view is registered and when an upload is offered.
// Most constants are irrelevant to the match. Do not copy the full block for a miss.
bool Perspective(const void* block, std::size_t offset, EyeRays& eye) noexcept {
    std::uint32_t ortho;
    return Argument(block, offset + kOrthogonal, &ortho, sizeof ortho) && !ortho &&
           Argument(block, offset, &eye, offsetof(EyeRays, viewport)) &&
           Argument(block, offset + kArea, &eye.viewport, sizeof eye.viewport) &&
           Argument(block, offset + kRay, &eye.hpos, sizeof eye.hpos);
}

bool FindCorrection(EyeRays& key) noexcept {
    const std::lock_guard guard(g_lock);
    for (std::size_t i = 0; i < g_eyes.size() && i < g_next; ++i) {
        const auto& eye = g_eyes[(g_next - 1 - i) % g_eyes.size()];
        if (!eye.shifted || std::memcmp(&key.hpos, &eye.hpos, sizeof eye.hpos) ||
            std::memcmp(&key.viewport, &eye.viewport, sizeof eye.viewport) ||
            std::memcmp(&key, &eye, offsetof(EyeRays, viewport))) continue;
        key.corrected = eye.corrected;
        return true;
    }
    return false;
}

// A mirrored pair has equal angular steps. Widening the first eye doubles its
// width and changes its clip-space centre from -c to (1-c)/2. Check both
// projections before treating a narrower viewport as one half of that grid.
bool SharesGrid(const EyeRays& left) noexcept {
    const auto close = [](float a, float b) { return std::abs(a - b) < .00001f; };
    for (std::size_t i = 0; i < g_eyes.size() && i < g_next; ++i) {
        const auto& right = g_eyes[(g_next - 1 - i) % g_eyes.size()];
        if (right.second || right.viewport[2] != 2 * left.viewport[2] || right.viewport[3] != left.viewport[3]) continue;
        return close(2 * right.projection[0], left.projection[0]) && close(right.projection[5], left.projection[5]) &&
               close(2 * right.centre[0] + left.centre[0], 1) && close(right.centre[1], left.centre[1]);
    }
    return false;
}
}  // namespace

void ResetEyeRays() noexcept {
    const std::lock_guard guard(g_lock);
    g_eyes = {};
    g_next = 0;
    g_alone = {};
    g_next_alone = 0;
}

void NoteAlone(const EyeRecord& record) noexcept {
    const std::lock_guard guard(g_lock);
    std::memcpy(&g_alone[g_next_alone++ % g_alone.size()], record.bytes.data() + kFrustum, sizeof(Sight));
}

bool IsAlone(const void* record) noexcept {
    Sight sight;
    std::int32_t index = -1;
    if (!Argument(record, kViewIndex, &index, sizeof index) || index != 0 || !Argument(record, kFrustum, &sight, sizeof sight)) return false;
    const std::lock_guard guard(g_lock);
    for (std::size_t i = 0; i < g_alone.size() && i < g_next_alone; ++i)
        if (sight == g_alone[i]) return true;
    return false;
}

bool MatchOcclusion(const void* block, OcclusionBlock& copy) noexcept {
    // XeGTAO starts at zero in both views. Check the rectangle as a fraction of the full target,
    // inverse target dimensions and both ray scales before considering this particular constants block.
    std::array<float, 14> data;
    if (!Argument(block, 0, &data, sizeof data)) return false;
    const auto close = [](float a, float b) { return std::abs(a - b) < 0.00001f; };
    if (!(data[0] > 0 && data[0] <= 1 && data[1] > 0 && data[1] <= 1 && data[2] > 0 && data[3] > 0 &&
          data[6] > 0 && data[7] > 0 && data[10] == -data[6] && data[11] == data[7] &&
          close(data[8] * data[0], 2 * data[6]) && close(data[9] * data[1], -2 * data[7]))) return false;
    const float width = data[0] / data[2], height = data[1] / data[3];
    const float step = data[12] * width / data[8];
    if (!(close(step, 1) || close(step, 2)) || !close(step, data[13] * height / data[9])) return false;
    std::array<float, 2> add{};
    bool matched = false;
    float narrow = 1;
    {
        const std::lock_guard guard(g_lock);
        for (std::size_t i = 0; i < g_eyes.size() && i < g_next; ++i) {
            const auto& eye = g_eyes[(g_next - 1 - i) % g_eyes.size()];
            if (!(std::abs(width - eye.viewport[2]) < .01f && std::abs(height - eye.viewport[3]) < .01f &&
                  close(data[6] * eye.projection[0], 1) && close(data[7] * eye.projection[5], 1))) continue;
            // The ray multiplier already accounts for the left tile's fraction
            // of the texture. Dividing by its width again doubles only the X step.
            if (eye.second && data[0] <= .5f && (eye.alone || SharesGrid(eye))) narrow = .5f;
            // An eye drawn alone may be wider than its tile: it is then more of the texture's width than half of what it is of its height.
            if (eye.alone && data[0] < data[1] && data[0] > .51f * data[1]) narrow = data[0] / data[1];
            if (narrow == 1 && !eye.shifted) return false;
            // The deferred pass counted the optical shift twice. This pass counted it zero times.
            add = {data[10] + (eye.hpos[2] - eye.corrected[0]), data[11] + (eye.hpos[3] - eye.corrected[1])};
            matched = true;
            break;
        }
    }
    if (!matched || !Argument(block, 0, copy.bytes.data(), copy.bytes.size()) ||
        std::memcmp(copy.bytes.data(), &data, sizeof data)) return false;
    if (narrow != 1) {
        const float dx = data[12] * narrow;
        std::memcpy(copy.bytes.data() + 0x30, &dx, sizeof dx);
    }
    std::memcpy(copy.bytes.data() + 0x28, add.data(), sizeof add);
    return true;
}

bool CorrectEyeUpload(const void* block, ViewBlock& copy) noexcept {
    EyeRays key;
    if (!Perspective(block, 0, key) || !FindCorrection(key)) return false;
    // Only apply the correction if every identifying byte still matches the private copy.
    auto* local = copy.bytes.data();
    if (!Argument(block, 0, local, copy.bytes.size())) return false;
    std::uint32_t ortho;
    std::memcpy(&ortho, local + kOrthogonal, sizeof ortho);
    if (ortho || std::memcmp(local + kRay, &key.hpos, sizeof key.hpos) ||
        std::memcmp(local + kArea, &key.viewport, sizeof key.viewport) ||
        std::memcmp(local, &key, offsetof(EyeRays, viewport))) return false;
    std::memcpy(local + kRay + 2 * sizeof(float), key.corrected.data(), sizeof key.corrected);
    return true;
}

bool NoteEyeRays(const void* context, const void* record) noexcept {
    Rect rect;
    EyeRays eye;
    const auto& p = eye.projection;
    const auto& viewport = eye.viewport;
    const auto& hpos = eye.hpos;
    std::int32_t index;
    Vec offset;
    if (!Argument(record, kViewIndex, &index, sizeof index) || (index != 0 && index != 1) ||
        !Argument(record, kUnjittered, &offset, sizeof offset) ||
        !Argument(context, kViewport, &rect, sizeof rect) || !Perspective(context, kBlock, eye)) return false;
    eye.alone = IsAlone(record);
    eye.second = index == 1 || eye.alone;
    const auto close = [](float a, float b) { return std::abs(a - b) < 0.00001f; };
    for (std::size_t i = 0; i < 4; ++i)
        if (!close(static_cast<float>(rect[i]), viewport[i])) return false;
    const float width = viewport[2], height = viewport[3];
    if (rect[0] || rect[1] || !(width >= 32 && height >= 16 && p[0] > 0.05f && p[0] < 5 &&
        p[5] > 0.05f && p[5] < 5 && close(p[11], -1) && close(p[15], 0) &&
        std::abs(offset[0]) < 1 && std::abs(offset[2]) < 1 && std::abs(p[8] + offset[0]) <= 4 / width &&
        std::abs(p[9] + offset[2]) <= 4 / height)) return false;
    // Only the native perspective reconstruction counts the optical offset twice.
    // Remove the extra unjittered term and leave the temporal sampling pattern alone.
    eye.centre = {offset[0], offset[2]};
    eye.shifted = !close(offset[0], 0) || !close(offset[2], 0);
    if (!eye.shifted && !eye.second) return false;
    if (!close(hpos[0], 2 / (width * p[0])) || !close(hpos[1], -2 / (height * p[5])) ||
        !close(hpos[2], (-1 + 2 * p[8]) / p[0]) || !close(hpos[3], (1 + 2 * p[9]) / p[5])) return false;
    eye.corrected = {hpos[2], hpos[3]};
    if (eye.shifted) {
        eye.corrected[0] += offset[0] / p[0];
        eye.corrected[1] += offset[2] / p[5];
    }
    const std::lock_guard guard(g_lock);
    g_eyes[g_next++ % g_eyes.size()] = eye;
    return true;
}

bool PrepareEye(void* context, const void* record, bool second) noexcept {
    return (second || IsAlone(record) || HoldToTile(context, record)) && NoteEyeRays(context, record);
}

bool IsFirstEye(const void* context) noexcept {
    std::int32_t index = -1;
    return Read(context, kViewIndex, &index, sizeof index) && index == 0;
}

bool IsSecondEye(const void* context) noexcept {
    std::int32_t index = -1;
    return Read(context, kViewIndex, &index, sizeof index) && index == 1;
}

SizeOfTarget::SizeOfTarget(const void* context, const void* target) noexcept {
    std::uint32_t size = 0;
    if (!Read(target, kTextureSize, &size, sizeof size) || !Read(context, kTargetSize, &was_, sizeof was_)) return;
    const std::array<std::int32_t, 2> whole{static_cast<std::int32_t>(size & 0x3FFF), static_cast<std::int32_t>((size >> 15) & 0x3FFF)};
    if (was_[0] <= 0 || was_[1] <= 0 || whole[0] < was_[0] || whole[1] < was_[1]) return;  // what is drawn lies within its target
    void* const at = const_cast<void*>(context);
    if (Write(at, kTargetSize, &whole, sizeof whole)) context_ = at;
}

SizeOfTarget::~SizeOfTarget() { Write(context_, kTargetSize, &was_, sizeof was_); }

void* Fog(const void* game) noexcept {
    for (const auto at : kFogOn) {
        std::uint8_t on = 0;
        if (!Read(game, at, &on, sizeof on) || !on) return nullptr;
    }
    const void *world = nullptr, *renderer = nullptr;
    std::byte* implementation = nullptr;
    if (!Read(game, kWorld, &world, sizeof world) || !Read(world, kRenderer, &renderer, sizeof renderer) ||
        !Read(renderer, kRendererImplementation, &implementation, sizeof implementation) || !implementation) return nullptr;
    return implementation + kFogInRenderer;
}

bool SampleWhereDrawn(void* parameters) noexcept {
    constexpr std::array<float, 4> identity{1, 1, 0, 0};
    return Write(parameters, kToneMapTransform, &identity, sizeof identity);
}

const void* EmptyInterface(const void* renderer) noexcept {
    const void *resolver = nullptr, *shared = nullptr, *texture = nullptr;
    if (!Read(renderer, 0xB0, &resolver, sizeof resolver) || !Read(resolver, 0x338, &shared, sizeof shared) ||
        !Read(shared, 0x20, &texture, sizeof texture)) return nullptr;
    return texture;
}

}  // namespace decima::tiles
