#pragma once

#include <cstddef>
#include <cstdint>

namespace decima::detail {
// DS2 1.10.89.0. See the hook map's render settings and SourceSetConsumer rows.
inline constexpr std::uintptr_t kRendererSlot = 0x6F366C0;
inline constexpr std::uintptr_t kModeCount = 0x6F38B28;
inline constexpr std::uintptr_t kModesSlot = 0x6F38B30;
inline constexpr std::size_t kAntialiasing = 0x90, kScale = 0x5D4, kDynamicResolution = 0x9C8;
}  // namespace decima::detail
