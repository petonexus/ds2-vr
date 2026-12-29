// How long the graphics card has worked, by Windows' own count: the one behind the Task Manager's "3D". All programs together, since
// the headset's own work on the card takes room from the pairs as well.
#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>
#include <optional>

namespace ds2 {

using CardWork = std::function<std::optional<std::int64_t>()>;  // in steps of 100 ns, to be read as differences; nothing: not known

// Of the card with this name. Each call asks Windows and takes up to half a millisecond, so no frame should wait for it.
// Paging: what Windows itself has it do, which is to move memory on and off the card. It is a part of All, as the game's own is.
enum class WorkOf : std::uint8_t { All, Game, Paging };
CardWork CardWorkReader(LUID card, WorkOf whose = WorkOf::All);

// Current demotions of this process in the local memory group. A separate number from non-local usage.
// Only sampled on the memory watch's thread. -1 if Windows has no reading.
std::int64_t DemotedMB(LUID card);

}  // namespace ds2
