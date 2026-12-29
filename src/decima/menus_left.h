// What the game's menus still hold once the root menu reads as closed. After a repatriation (run S038) the page of
// the loading screen stayed drawn over a live, playable game for more than a minute, with the root menu empty. This names
// what was left, for the log. It is only read.
#pragma once

#include <cstdint>
#include <string>

namespace decima {

// One line for the log, or empty when this is not the known build or a pointer does not lead where it should.
std::string MenusLeft(const void* ui_load);
std::string MenusLeftAt(std::uintptr_t image);

// The root menu is closed and the game still keeps the pictures of its menus. In play they are gone by the time first person
// is back (all returns of run S026), so with it in the player's hands this is a page that never closed.
bool MenusDrawn(const void* ui_load);
bool MenusDrawnAt(std::uintptr_t image);

// Page 8 leaves the stack alone while it asks a question. 0 for its map, 1 or 2 for the two
// observed questions, -1 for unknown. Call only for a settled route stack.
int RouteQuestion(std::uintptr_t menus, std::uintptr_t root);

}  // namespace decima
