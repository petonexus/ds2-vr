// A text of the game as the mod's own pictures show it: the words, without the marks that the game's menus lay them out with.
#pragma once

#include <cstddef>
#include <string_view>

namespace decima {

// Whether this is a line of plain words: good UTF-8, no style tag left in it and no place for a value that was never filled in.
bool PlainText(std::string_view text) noexcept;
// Line breaks and style tags go, and so do double spaces. Returns how many bytes are kept; the rest become zeros.
std::size_t Words(char* text, std::size_t count) noexcept;

}  // namespace decima
