// A development command for issue 159: the game's own menus are told that the mouse is over one place of the screen, to see whether
// an item lights up there. There is no ray and no click yet. Until the first `menu point` nothing of the game is touched.
#pragma once

#include <cstddef>

namespace live { struct Host; }

namespace ds2 {

// "menu mouse": where the game keeps the pointer, and what lies under it.
// "menu point X Y": it is there for three seconds, in parts of the window from its upper left corner. "menu point off": no longer.
bool MenuPointerCommand(const live::Host& host, const char* request, char* answer, std::size_t size);

}  // namespace ds2
