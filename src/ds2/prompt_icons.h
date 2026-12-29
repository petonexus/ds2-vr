// The game's prompts name the button of the controller that works. In the world the mod gives the buttons other meanings
// (core::WorldButtons), and the game knows nothing of them: it drew its own Y where the right A is the one to press.
//
// Three numbers of the running game (`game set`). Ours in the prompts are the standard since his test of 25 December 2026:
//   prompts.own     0: the game's own pictures, of the right button. 1: ours (core::DrawControl) in the prompts. 2: ours wherever the
//                   game draws a button for an action, so in the menus, the help lines, the wheels and the map too
//   prompts.hands   1: beside the button the gesture that does the same. 0: the button alone
//   prompts.places  1: a button by its place on the controller, for controllers with other letters than A, B, X and Y
// Ours need the VR session: a player with a pad and no headset keeps the game's.
#pragma once

#include <cstdint>
#include <string>

#include "core/live.h"

namespace ds2 {

void StartPromptIcons(const live::Host& host);
// Once a frame of the headset, whether the controllers have the world's layout now, or else a menu's, and whether he holds one of them:
// with a pad in his hands a menu keeps the pad's pictures. Without a new call the game's own icons come back.
void NameWorldButtons(bool world, bool holds, std::uint64_t now) noexcept;
std::string PromptIconsJson(std::uint64_t now);

}  // namespace ds2
