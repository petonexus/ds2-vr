// Temporary graphics preferences for VR sessions on DS2 1.10.89.0.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "decima/signatures.h"

namespace decima {

using LoadGraphicsOptions = bool(void* settings, void* options, std::uint8_t profile);
using SaveGraphicsOptions = bool(void* settings, const void* options, std::uint8_t profile);

inline constexpr Signature kGraphicsOptionSignatures[] = {
    {"NxSettingsImpl load graphics options", "4C 8B DC 49 89 6B 20 56 57 41 54 41 56 41 57 48 83 EC 40 48 8B 01 4D 8D 4B 08"},
    {"NxSettingsImpl save graphics options", "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 56 41 57 48 83 EC 20 48 8B 01 4C 8B F2 45 0F B6 F8"},
};

struct GraphicsOptionsSites {
    std::uint32_t load, save;
    bool operator==(const GraphicsOptionsSites&) const = default;
};

inline constexpr GraphicsOptionsSites kGraphicsOptionsSites{0xCFF620, 0xCFF7F0};
inline constexpr std::uint32_t kGraphicsServiceTable = 0x32205B8;
inline constexpr std::uint8_t kDesktopGraphicsProfile = 0;
inline constexpr std::size_t kGraphicsOptionsBytes = 0x108;
inline constexpr std::size_t kDynamicTarget = 0x50;
// DS2 builds the list from the selected monitor's refresh rate.
constexpr bool KnownDynamicTarget(std::uint32_t hz) { return !hz || (hz >= 25 && hz <= 500); }

std::optional<GraphicsOptionsSites> LocateGraphicsOptions(std::span<const std::uint8_t> mapped_image,
                                                          std::string& problem);

struct GraphicsOptions {
    std::uint32_t antialiasing, upscale_method, frame_generation;
    float motion_blur;
    std::uint8_t lens_flares;
    std::uint32_t dynamic_target = 0;
    bool operator==(const GraphicsOptions&) const = default;
};

// After a successful private load, before native startup. Returns the original override fields.
// The default caps shadow, object, cloud, occlusion and reflection costs while saving is suppressed.
// Ultra Performance sets each recognised group to its selected level, even above a lower desktop setting.
std::optional<GraphicsOptions> ApplyGraphicsOff(std::span<std::byte> options, std::uint8_t profile,
                                               bool native_loaded, bool use_saved_quality = false,
                                               const std::array<int, 8>* ultra = nullptr) noexcept;

}  // namespace decima
