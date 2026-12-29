// First person where the game has a mirror surface, such as still water. The two eyes are built from a single view of the game, and near
// such a surface the game draws two, so the headset's head was refused there and the flat screen stayed (run S053: a set of
// two views, with VR off too). While the headset's session runs and he is on foot or on a ride, or on his way back after a death, the
// game is told of no surface. It then lays out a single view, as it does by itself where none is near, and the surface has no mirrored
// picture. That holds on the flat screen too while he can move: his eyes come only after a single view has been seen, so the surface
// has to rest before they are asked for. The game keeps it in scenes and menus, in the player's room and without the headset's session.
// `game set mirror.rest 0` leaves the game alone, from the moment that no pair has the renderer's settings. Unseen in the game.
#pragma once

#include <string>

#include "core/live.h"

namespace ds2 {

void HookMirrors(const live::Host& host);
// Once per frame of the game, from its thread. `drawing`: the headset's session runs. `eyes`: the picture is to be his eyes'.
// `pair`: a pair still has the renderer's settings. The mirror comes back only after that, by the switch too, or the game would lay out
// its two views, and write their modes, over the ones that the pair is about to give back.
void RestMirrors(bool drawing, bool eyes, bool in_room, bool pair) noexcept;
// How many surfaces the game has here, near or not, and whether they are held back now.
std::string MirrorReport();

}  // namespace ds2
