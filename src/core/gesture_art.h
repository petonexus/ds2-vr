// Small drawings of what a test asks for: the player, his hands and where they go. They stand beside the text of a check in the panel
// and in the guide of a test, where they are about 110 pixels large, so they show more than the pictures of the buttons can.
// White is the player or the thing, amber is what the hands do. art_shapes.h says how they are written down.
#pragma once

#include <span>
#include <string_view>

namespace core {

struct GestureArt {
    std::string_view name, text;
};
std::span<const GestureArt> Gestures();

// The text of a gesture or of a control's picture (control_art.h) by its name. Empty for a name that is none.
std::string_view ArtNamed(std::string_view name);

}  // namespace core
