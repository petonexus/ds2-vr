#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace decima {

struct RenderSettings {
    std::int32_t antialiasing;
    bool dynamic_resolution;
    float scale;
    std::array<std::uint8_t, 2> modes;
    bool operator==(const RenderSettings&) const = default;
};

std::optional<RenderSettings> ReadRenderSettings(const void* renderer, const void* modes) noexcept;
std::optional<RenderSettings> ObserveRenderSettings(const void* consumer_renderer) noexcept;
constexpr RenderSettings kNativePico{5, false, 1.0f, {0, 3}};
constexpr bool ScaledPico(RenderSettings settings) noexcept {
    const float scale = settings.scale;
    settings.scale = 1.0f;
    // Quality is about two thirds, with small differences due to rounding.
    return settings == kNativePico && scale >= 0.66f && scale <= 0.67f;
}
// The part of its size, in each direction, at which a pair is drawn before DLSS brings it to full size, until the player
// chooses another.
inline constexpr float kStandardEyeScale = 0.6f;
constexpr std::int32_t DrawnLength(std::int32_t length, float scale) noexcept {
    const float exact = static_cast<float>(length) * scale;
    const auto down = static_cast<std::int32_t>(exact);
    return (down + (static_cast<float>(down) < exact ? 1 : 0) + 7) / 8 * 8;
}
// The scale that has the game draw a picture of this size at about `wanted` of it, a number kept from 0.5 to 1. The game
// draws each side up to a multiple of eight, and a pair holds two eyes: the width goes down to a multiple of 16, so that both
// eyes get the same whole number of blocks (2064 x 864 for 60% of 3440 x 1440). DLSS refuses less than half of the full size,
// so the width does not go below that: 50% of 3440 is 1728. The float lies in the middle of those that give exactly that size,
// whether the game multiplies in float or in double, never a block more on either side: 0.6f itself gives 872 lines out of
// 1440, not 864. The whole picture is exactly 1. A picture under 16 wide is left whole.
float SnapEyeScale(float wanted, std::int32_t width, std::int32_t height) noexcept;
// How a pair is drawn from this baseline: smaller by `scale` and with DLSS, or else at full size without any smoothing.
std::optional<RenderSettings> StereoRenderSettings(const RenderSettings& baseline, bool dlss = false, float scale = 1.0f) noexcept;
constexpr bool UsesDlss(const RenderSettings& stereo) noexcept { return stereo.antialiasing == 8; }

struct ArenaEye {
    float selector;
    std::array<double, 3> translation;
    std::array<std::int32_t, 3> origin;
    std::array<float, 16> matrix;
};

struct RenderOutput {
    std::int32_t count, mode;
    std::array<std::int32_t, 4> sizes;
    float requested;
    float mip_bias;  // in steps of mip, the same for both eyes: see the hook map
    std::array<std::int32_t, 4> first, second;  // viewports in drawing order
    std::array<ArenaEye, 2> eyes;
};
std::optional<RenderOutput> ReadRenderOutput(const void* renderer) noexcept;

}  // namespace decima
