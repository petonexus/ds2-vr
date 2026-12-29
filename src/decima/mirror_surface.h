// The game's mirror surfaces, such as still water. While one is near the camera the game draws its one camera twice: a mirrored view
// over the whole output first (mode 2, flags 2), then its own (mode 0, flags 1), as one set of two views.
#pragma once

#include <cstddef>

#include "decima/signatures.h"

namespace decima::mirror {

// MirrorSurfaceObjectManager looks for the nearest surface once per frame, before the views are laid out.
inline constexpr Signature kPick{"MirrorSurfacePick", "48 8B C4 48 89 50 10 48 89 48 08 53 48 81 EC 40 01 00 00"};

// What it asks for its surfaces: a list, or null, with which it goes on as where none is near. Nobody else calls it. Its own bytes
// fit two more functions of the build, so it is found through the call.
using List = const void*(const void* manager);
List* ListOf(const void* pick) noexcept;

// How many surfaces the list has, near or not. 0 when it cannot be read.
int Count(const void* list) noexcept;

}  // namespace decima::mirror
