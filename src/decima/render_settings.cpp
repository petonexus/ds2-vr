#include "decima/render_settings.h"
#include "decima/eye_records.h"

#include <windows.h>

#include <algorithm>
#include <cmath>

#include "decima/render_settings_layout.h"

namespace decima {
namespace {
bool Read(std::uintptr_t address, auto& data) noexcept {
    SIZE_T size = 0;
    return address && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
                                        &data, sizeof data, &size) && size == sizeof data;
}
}  // namespace

std::optional<RenderSettings> ReadRenderSettings(const void* renderer, const void* modes) noexcept {
    const auto address = reinterpret_cast<std::uintptr_t>(renderer);
    RenderSettings result{};
    std::uint8_t dynamic = 0;
    if (!address || !Read(address + detail::kAntialiasing, result.antialiasing) || !Read(address + detail::kScale, result.scale) ||
        !Read(address + detail::kDynamicResolution, dynamic) || !Read(reinterpret_cast<std::uintptr_t>(modes), result.modes) ||
        dynamic > 1 || !std::isfinite(result.scale)) return {};
    result.dynamic_resolution = dynamic != 0;
    return result;
}

std::optional<RenderSettings> ObserveRenderSettings(const void* consumer_renderer) noexcept {
    // DS2 1.10.89.0. The instance must match RCX in the active consumer, including after the sample.
    const auto image = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const void* current = nullptr;
    const void* modes = nullptr;
    if (!image || !consumer_renderer || !Read(image + detail::kRendererSlot, current) || current != consumer_renderer ||
        !Read(image + detail::kModesSlot, modes) || !modes) return {};
    const auto sample = ReadRenderSettings(current, modes);
    const void* refreshed = nullptr;
    if (!Read(image + detail::kRendererSlot, refreshed) || refreshed != current ||
        !Read(image + detail::kModesSlot, refreshed) || refreshed != modes) return {};
    return sample;
}

std::optional<RenderOutput> ReadRenderOutput(const void* renderer) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(renderer);
    RenderOutput result{};
    std::uintptr_t arena = 0, confirmed = 0;
    EyeSourceSet header{};
    if (!base || !Read(base + 0x8F0, arena) || !Read(arena, header) || !header.records ||
        (header.count != 1 && header.count != 2) || header.size != header.count ||
        !Read(base + 0x5C4, result.sizes) || !Read(base + 0x5D8, result.mode) ||
        !Read(base + 0xA14, result.requested) || !Read(base + 0xA18, result.mip_bias) ||
        !std::isfinite(result.requested) || !std::isfinite(result.mip_bias)) return {};
    result.count = header.count;
    if (result.count == 2) {
        for (std::size_t i = 0; i < result.eyes.size(); ++i) {
            const auto record = reinterpret_cast<std::uintptr_t>(header.records) + i * kEyeRecordBytes;
            auto& eye = result.eyes[i];
            if (!Read(record + 0x14, eye.selector) || !Read(record + 0x430, eye.translation) ||
                !Read(record + 0x8C4, eye.origin) || !Read(record + 0x220, eye.matrix) ||
                !std::isfinite(eye.selector)) return {};
        }
    }
    const auto viewport = reinterpret_cast<std::uintptr_t>(header.records) + 0x200;
    if (!Read(viewport, result.first) || (result.count == 2 && !Read(viewport + kEyeRecordBytes, result.second)) ||
        !Read(base + 0x8F0, confirmed) || confirmed != arena) return {};
    return result;
}

float SnapEyeScale(float wanted, std::int32_t width, std::int32_t height) noexcept {
    if (width < 16 || height < 1) return 1.0f;
    const double part = std::clamp(wanted, 0.5f, 1.0f);
    // A float such as 0.65f is a hair under the 65% it stands for, and must not lose a block of 16 for that.
    const auto blocks = static_cast<std::int64_t>(std::floor(part * width / 16 + 1e-4));
    const std::int32_t half = ((width + 1) / 2 + 15) / 16 * 16;  // the least DLSS takes, to the next multiple of 16
    const auto drawn = static_cast<std::int32_t>(std::clamp<std::int64_t>(blocks * 16, half, width / 16 * 16));
    const std::int64_t lines = (static_cast<std::int64_t>(height) * drawn + width - 1) / width;  // as many, to the next whole one
    const auto tall = static_cast<std::int32_t>((lines + 7) / 8 * 8);
    if (drawn == width && tall == height) return 1.0f;  // the whole picture, DLSS as anti-aliasing alone
    // Every scale from just above (drawn - 8) / width to drawn / width gives that width, and likewise for the height. Not known
    // whether the game multiplies in float or in double, so take the middle of what both sides allow, far from either edge,
    // and never under half.
    const double low = std::max({0.5, (drawn - 8.0) / width, (tall - 8.0) / height});
    const double high = std::min(static_cast<double>(drawn) / width, static_cast<double>(tall) / height);
    float scale = static_cast<float>((low + high) / 2);
    if (DrawnLength(width, scale) == drawn && DrawnLength(height, scale) == tall) return scale;
    scale = static_cast<float>(high);  // a range too narrow for its middle: the largest scale that gives that size
    while (DrawnLength(width, scale) > drawn || DrawnLength(height, scale) > tall) scale = std::nextafter(scale, 0.0f);
    return scale;
}

std::optional<RenderSettings> StereoRenderSettings(const RenderSettings& baseline, bool dlss, float scale) noexcept {
    if (baseline.dynamic_resolution || baseline.modes != std::array<std::uint8_t, 2>{0, 3}) return {};
    const bool plain = baseline.scale == 1.0f && (baseline.antialiasing == 0 || baseline.antialiasing == 1);
    if (!plain && baseline != kNativePico && !(baseline.antialiasing == 8 && baseline.scale == 0.5f) &&
        !(dlss && ScaledPico(baseline) && scale <= kStandardEyeScale)) return {};
    if (dlss) return scale >= 0.5f && scale <= 1.0f ? std::optional(RenderSettings{8, false, scale, {0, 1}}) : std::nullopt;
    return RenderSettings{plain ? baseline.antialiasing : 0, false, 1.0f, {0, 1}};
}

}  // namespace decima
