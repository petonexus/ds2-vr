#include "decima/clouds.h"

#include <windows.h>
#include <dxgiformat.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "decima/eye_records.h"
#include "decima/memory.h"
#include "decima/render_settings_layout.h"

namespace decima::clouds {
namespace {

constexpr std::size_t kTextureSize = 0x2C;  // width in bits 0 to 13, height in bits 15 to 28
constexpr std::size_t kNearPlane = 0x60;    // of a view context
constexpr std::int32_t kFlatLens = 1;       // of its camera: no perspective
constexpr int kStray = 2;                   // pixels that a band may lie beyond the picture

bool InDirect3D(std::uintptr_t code) noexcept {
    HMODULE owner = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(code), &owner) || !owner) return false;
    for (const wchar_t* name : {L"D3D12Core.dll", L"d3d12.dll", L"sl.interposer.dll"})
        if (GetModuleHandleW(name) == owner) return true;
    return false;
}

}  // namespace

Span SecondEye(float first_left, float first_right, float second_left, float second_right) noexcept {
    // The first record spans two widths of its eye in tangent, evenly across its pixels: from 2L + R to its left, to R.
    const float width = 2 * (first_left + first_right), left_edge = 2 * first_left + first_right;
    return {(left_edge - second_left) / width, (left_edge + second_right) / width};
}

std::optional<Band> BandOf(const Reach& wide, const Reach& second, const Extent& wide_view, const Extent& tile, int picture_width,
                           int target_width) noexcept {
    // The wide record reaches 2L + R to the left and R to the right; the second eye's own record reaches its own two sides.
    const float first_right = wide.right, first_left = (-wide.left - wide.right) / 2;
    if (!(first_right > 0 && first_left > 0 && second.right > 0 && second.left < 0 && picture_width > 0 && target_width > 0 &&
          wide_view.from >= 0 && wide_view.to > wide_view.from && wide_view.to <= target_width && tile.from == 0 &&
          tile.to > 0 && tile.to <= target_width)) return {};
    // The frame number can survive a resize. Never read a band from another split or
    // from rows outside this trace. The game rounds the left tile down to eight columns.
    const auto drawn = wide_view.to - wide_view.from;
    if ((tile.to != EyeSplit(drawn) && 2LL * tile.to != drawn) ||
        wide_view.top != tile.top || wide_view.bottom != tile.bottom || tile.top < 0 || tile.bottom < tile.top ||
        !std::isfinite(second.right - second.left) || !std::isfinite(wide.right - wide.left)) return {};
    const auto span = SecondEye(first_left, first_right, -second.left, second.right);
    const double scale = static_cast<double>(picture_width) / target_width;
    const double width = std::round(tile.to * scale);
    const double from = std::round(wide_view.from * scale + static_cast<double>(span.from) * (wide_view.to - wide_view.from) * scale);
    // At reduced scale the right of the texture still holds old pixels. Allow rounding only inside this frame's trace.
    const double first = std::round(wide_view.from * scale), last = std::round(wide_view.to * scale) - width;
    if (!std::isfinite(from) || width < 1 || 2 * width > picture_width || first > last ||
        from < first - kStray || from > last + kStray)
        return {};
    return Band{static_cast<int>(std::clamp(from, first, last)), static_cast<int>(width)};
}

bool IsCloudPicture(const PictureShape& shape) noexcept {
    // The origin need not be a multiple of four. Only plain colour formats support arbitrary columns in a single plane.
    switch (shape.format) {
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
        case DXGI_FORMAT_R16G16B16A16_UNORM:
        case DXGI_FORMAT_R11G11B10_FLOAT:
        case DXGI_FORMAT_R10G10B10A2_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_R16G16_FLOAT:
        case DXGI_FORMAT_R16_FLOAT:
        case DXGI_FORMAT_R32_FLOAT:
        case DXGI_FORMAT_R8_UNORM:
            break;
        default:
            return false;
    }
    return shape.dimension == kTexture2D && shape.mips == 1 && shape.layers == 1 && shape.width > kLargerThanFallback &&
           shape.height > kLargerThanFallback;
}

std::optional<Reach> ReadReach(const void* view_context) noexcept {
    const auto at = reinterpret_cast<std::uintptr_t>(view_context);
    Reach reach;
    static_assert(kReachRight == kReachLeft + offsetof(Reach, right));
    if (!at || !ReadMemory(at + kReachLeft, reach)) return {};
    return reach;
}

std::optional<Extent> ReadViewport(const void* view_context) noexcept {
    const auto at = reinterpret_cast<std::uintptr_t>(view_context);
    std::int32_t rect[4];
    if (!at || !ReadMemory(at + kViewport, rect) || rect[2] <= rect[0] || rect[3] <= rect[1]) return {};
    return Extent{rect[0], rect[2], rect[1], rect[3]};
}

unsigned BandRows(const void* target, const Extent& wide, const Extent& tile, unsigned width, unsigned height) noexcept {
    std::uint32_t size = 0;
    if (!target || wide.top || tile.top || wide.bottom != tile.bottom || tile.bottom <= 0 ||
        !ReadMemory(reinterpret_cast<std::uintptr_t>(target) + kTextureSize, size)) return height;
    const unsigned full = (size >> 15) & 0x3FFF;
    if (full != 2ull * height || (size & 0x3FFF) != 2ull * width || !full ||
        wide.from || tile.from || wide.to <= 0 || wide.to > static_cast<int>(size & 0x3FFF) ||
        wide.to % 2 || tile.to != wide.to / 2) return height;
    // Colorize clamps all cloud inputs half a texel inside the drawn rectangle.
    // Round up, leaving two more rows for filtering at the lower edge.
    return std::min(height, (static_cast<unsigned>(tile.bottom) + 1) / 2 + 2);
}

std::optional<int> ReadWidth(const void* texture) noexcept {
    const auto at = reinterpret_cast<std::uintptr_t>(texture);
    std::uint32_t size = 0;
    if (!at || !ReadMemory(at + kTextureSize, size) || !(size & 0x3FFF)) return {};
    return static_cast<int>(size & 0x3FFF);
}

void* CommandListOf(const void* context) noexcept {
    const auto at = reinterpret_cast<std::uintptr_t>(context);
    std::uintptr_t list = 0;
    if (!at || !ReadMemory(at + kContextCommandList, list) || !IsDirect3DObject(reinterpret_cast<const void*>(list))) return nullptr;
    return reinterpret_cast<void*>(list);
}

const void* CirrusOf(const void* world) noexcept {
    std::uintptr_t table = 0, slot = 0;
    const void* texture = nullptr;
    if (!world || !ReadMemory(reinterpret_cast<std::uintptr_t>(world) + 0xD0, table) || !table ||
        !ReadMemory(table + 0x408, slot) || !slot || !ReadMemory(slot + 0x10, texture)) return nullptr;
    return texture;
}

const void* CirrusTexture() noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const void* world = nullptr;
    return base && ReadMemory(base + detail::kRendererSlot, world) ? CirrusOf(world) : nullptr;
}

bool ReadsOnly(const void* context, const void* picture) noexcept {
    const auto gpu = reinterpret_cast<std::uintptr_t>(context);
    std::uintptr_t table = 0;
    std::uint32_t count = 0;
    if (!gpu || !picture || !ReadMemory(gpu + 0xDB0, table) || !table || !ReadMemory(gpu + 0xDBC, count) || count > 4096)
        return false;
    constexpr unsigned stride = 0x48, batch = 32;
    std::array<std::byte, stride * batch> bytes;
    for (unsigned first = 0; first < count; first += batch) {
        const unsigned rows = std::min(batch, count - first);
        if (!ReadMemory(table + first * stride, bytes.data(), rows * stride)) return false;
        for (unsigned j = 0; j < rows; ++j) {
            const auto* row = bytes.data() + j * stride;
            if (row[0x40] == std::byte{}) continue;
            const void* key = nullptr;
            std::memcpy(&key, row, sizeof key);
            if (key != picture) continue;
            std::uint32_t parts = 0, cell = 0;
            std::memcpy(&parts, row + 0x18, sizeof parts);
            std::memcpy(&cell, row + 0x1C, sizeof cell);
            return parts == 1 && cell == (0xFFFF0000u | kCloudPictureState);
        }
    }
    return false;
}

bool TraceWholeSky(const void* state, void* block) noexcept {
    const auto at = reinterpret_cast<std::uintptr_t>(state), constants = reinterpret_cast<std::uintptr_t>(block);
    std::uintptr_t nearest = 0, farthest = 0, held = 0;
    float plane = 0;
    if (!at || !constants || !ReadMemory(at + kStateNearest, nearest) || !nearest || !ReadMemory(at + kStateFarthest, farthest) || !farthest ||
        !ReadMemory(constants + kBlockNearest, held) || held != nearest || !ReadMemory(constants + kBlockFarthest, held) || held != farthest ||
        !ReadMemory(constants + kBlockFarPlane, plane) || !(plane > 100 && plane < 1e6f)) return false;
    constexpr float kBeforeEverything = 0.05f;  // metres: the value of the run in the header
    std::memcpy(static_cast<std::byte*>(block) + kBlockFarPlane, &kBeforeEverything, sizeof kBeforeEverything);
    return true;
}

std::optional<Lens> LensOf(const void* view_context) noexcept {
    // A view context keeps its camera from +0x20 on: the near plane at +0x60, its four sides, and what kind of lens it is.
    struct Camera {
        float nearest, farthest, top, bottom, left, right;
        std::int32_t kind;
    } camera;
    static_assert(offsetof(Camera, left) == kReachLeft - kNearPlane);
    const auto at = reinterpret_cast<std::uintptr_t>(view_context);
    if (!at || !ReadMemory(at + kNearPlane, camera) || camera.kind == kFlatLens || !(camera.nearest > 0)) return {};
    const Lens lens{camera.left / camera.nearest, camera.right / camera.nearest, camera.bottom / camera.nearest, camera.top / camera.nearest};
    for (const float side : {lens.left, lens.right, lens.bottom, lens.top})
        if (!std::isfinite(side) || std::abs(side) > 100) return {};
    if (!(lens.left < 0 && lens.right > 0 && lens.bottom < 0 && lens.top > 0)) return {};
    return lens;
}

bool IsEvenLens(const Lens& given, const Lens& own, float nearest, float farthest) noexcept {
    if (nearest != 1 || farthest != 32000 || given.left != -given.right || given.bottom != -given.top) return false;
    // The game takes the tangent of half the angle from top to bottom, and the width from the shape of the view.
    const float half = std::tan((std::atan(own.top) - std::atan(own.bottom)) / 2);
    const float wide = half * (own.right - own.left) / (own.top - own.bottom);
    return std::abs(given.top - half) < 0.01f * half && std::abs(given.right - wide) < 0.01f * wide;
}

bool IsDirect3DObject(const void* object) noexcept {
    std::uintptr_t table = 0, query = 0;
    return object && ReadMemory(reinterpret_cast<std::uintptr_t>(object), table) && ReadMemory(table, query) && InDirect3D(query);
}

}  // namespace decima::clouds
