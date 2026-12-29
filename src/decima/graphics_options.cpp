#include "decima/graphics_options.h"

#include <bit>
#include <cstring>

#include "decima/locate.h"

namespace decima {
namespace {

constexpr std::size_t kAntialiasing = 0x8C, kUpscaleMethod = 0xC4, kFrameGeneration = 0x100, kMotionBlur = 0x70;
constexpr std::size_t kOcclusion = 0x6C, kReflections = 0x88, kClouds = 0xAC;
constexpr std::size_t kShadowQuality = 0x60, kShadowResolution = 0x64, kLevelOfDetail = 0x7C;
// The game copies this byte once, at start-up, to the switch of its lens flares (0x3B34D67, at 0x6718AD), which draws for any
// value but 0. Inferred, not seen: each eye places its flares by a whole-target rectangle, so in the headset people's lights
// seem to float at the eyes.
constexpr std::size_t kLensFlares = 0x85;

std::uint32_t Read(std::span<const std::byte> options, std::size_t offset) noexcept {
    std::uint32_t value;
    std::memcpy(&value, options.data() + offset, sizeof value);
    return value;
}

void Disable(std::span<std::byte> options, std::size_t offset) noexcept {
    constexpr std::uint32_t disabled = 0;
    std::memcpy(options.data() + offset, &disabled, sizeof disabled);
}

}  // namespace

std::optional<GraphicsOptionsSites> LocateGraphicsOptions(std::span<const std::uint8_t> mapped_image,
                                                          std::string& problem) {
    const auto sites = LocateAll(mapped_image, kGraphicsOptionSignatures, problem);
    if (sites.size() != 2) return {};
    const GraphicsOptionsSites found{sites[0], sites[1]};
    if (found != kGraphicsOptionsSites) {
        problem = "the graphics options sites do not match DS2 1.10.89.0";
        return {};
    }
    return found;
}

std::optional<GraphicsOptions> ApplyGraphicsOff(std::span<std::byte> options, std::uint8_t profile,
                                               bool native_loaded, bool use_saved_quality) noexcept {
    if (!native_loaded || profile != kDesktopGraphicsProfile || options.size() != kGraphicsOptionsBytes) return {};
    const GraphicsOptions previous{
        Read(options, kAntialiasing), Read(options, kUpscaleMethod), Read(options, kFrameGeneration),
        std::bit_cast<float>(Read(options, kMotionBlur)),
        std::to_integer<std::uint8_t>(options[kLensFlares]),
    };
    if (previous.antialiasing > 6 || previous.upscale_method > 4 || previous.frame_generation > 3 ||
        !(previous.motion_blur >= 0 && previous.motion_blur <= 100)) return {};
    Disable(options, kAntialiasing);
    Disable(options, kUpscaleMethod);
    Disable(options, kFrameGeneration);
    Disable(options, kMotionBlur);
    options[kLensFlares] = std::byte{0};
    if (use_saved_quality) return previous;
    // These caps are private to the desktop load while the corresponding save is suppressed.
    // Keep texture, terrain and filtering intact. Leave unrecognised and lower settings alone.
    const auto cap = [&](std::size_t field, std::uint32_t first, std::uint32_t last, std::uint32_t level) {
        const auto value = Read(options, field);
        if (first <= value && value <= last) std::memcpy(options.data() + field, &level, sizeof level);
    };
    cap(kOcclusion, 3, 3, 2);
    cap(kReflections, 4, 5, 2);
    cap(kShadowQuality, 3, 5, 2);
    cap(kShadowResolution, 4, 5, 3);
    cap(kLevelOfDetail, 4, 4, 3);
    cap(kClouds, 3, 3, 2);
    return previous;
}

}  // namespace decima
