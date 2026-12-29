// The panel's type: Barlow Condensed by The Barlow Project Authors, under the SIL Open Font License 1.1, built into the mod
// (cmake/dependencies.cmake). Light, condensed and plain, like the game's own interface.
#pragma once

#include <cstdint>
#include <span>

namespace render {

std::span<const std::uint8_t> PanelFontLight();
std::span<const std::uint8_t> PanelFontRegular();
std::span<const std::uint8_t> PanelFontMedium();

}  // namespace render
