#include "decima/graphics_options.h"

#include <algorithm>
#include <bit>
#include <cstring>

#include "decima/locate.h"

namespace decima {
namespace {

constexpr std::size_t kAntialiasing = 0x8C, kUpscaleMethod = 0xC4, kFrameGeneration = 0x100, kMotionBlur = 0x70;
constexpr std::size_t kTextureQuality = 0x58, kTextureFiltering = 0x5C, kTerrainQuality = 0xA4;
constexpr std::size_t kScreenShadows = 0x90, kVolumetricLighting = 0x94, kTranslucencyQuality = 0x98;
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
                                               bool native_loaded, bool use_saved_quality, const std::array<int, 8>* ultra) noexcept {
    if (!native_loaded || profile != kDesktopGraphicsProfile || options.size() != kGraphicsOptionsBytes) return {};
    const GraphicsOptions previous{
        Read(options, kAntialiasing), Read(options, kUpscaleMethod), Read(options, kFrameGeneration),
        std::bit_cast<float>(Read(options, kMotionBlur)),
        std::to_integer<std::uint8_t>(options[kLensFlares]),
        Read(options, kDynamicTarget),
    };
    if (previous.antialiasing > 6 || previous.upscale_method > 4 || previous.frame_generation > 3 ||
        !KnownDynamicTarget(previous.dynamic_target) || !(previous.motion_blur >= 0 && previous.motion_blur <= 100)) return {};
    Disable(options, kDynamicTarget);
    Disable(options, kAntialiasing);
    Disable(options, kUpscaleMethod);
    Disable(options, kFrameGeneration);
    Disable(options, kMotionBlur);
    options[kLensFlares] = std::byte{0};
    if (use_saved_quality) return previous;
    // Only replace values inside the known range of the desktop field.
    const auto set = [&](std::size_t field, std::uint32_t first, std::uint32_t last, std::uint32_t level) {
        const auto value = Read(options, field);
        if (first <= value && value <= last) std::memcpy(options.data() + field, &level, sizeof level);
    };
    if (ultra && std::ranges::all_of(*ultra, [](int level) { return 0 <= level && level <= 2; })) {
        const auto& [textures, clouds, terrain, shadows, detail, reflections, occlusion, translucency] = *ultra;
        set(kTextureQuality, 0, 3, textures);
        set(kTextureFiltering, 0, 4, textures * 2);
        set(kClouds, 0, 3, clouds);
        set(kVolumetricLighting, 0, 2, clouds);
        set(kTerrainQuality, 0, 3, terrain);
        set(kShadowQuality, 0, 5, shadows + 1);
        set(kShadowResolution, 0, 5, shadows + 1);
        if (options[kScreenShadows] <= std::byte{1}) options[kScreenShadows] = shadows ? std::byte{1} : std::byte{0};
        set(kLevelOfDetail, 0, 4, detail + 1);
        // Low disables both effects. The two higher levels stay below the ray tracing modes.
        set(kReflections, 0, 5, reflections);
        set(kOcclusion, 0, 3, occlusion);
        set(kTranslucencyQuality, 0, 1, translucency == 2 ? 1u : 0u);
        return previous;
    }
    // Regular VR keeps texture, terrain, filtering and lower settings intact.
    set(kOcclusion, 3, 3, 2);
    set(kReflections, 4, 5, 2);
    set(kShadowQuality, 3, 5, 2);
    set(kShadowResolution, 4, 5, 3);
    set(kLevelOfDetail, 4, 4, 3);
    set(kClouds, 3, 3, 2);
    return previous;
}

}  // namespace decima
