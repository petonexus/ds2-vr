// The small drawings that stand under the name of a control in the panel's Controls tab: the button, or what the hand does.
#pragma once

#include <span>
#include <string_view>

namespace core {

// The names (core/gesture_art.h) for the row of `control` in the table of docs/LIVE.md. None for a title.
std::span<const std::string_view> PicturesOf(std::string_view control);

}  // namespace core
