// The `menu` command: which pages the root menu controller holds right now, so a tool can tell the title from a notice
// before it presses anything.
#pragma once

#include <cstddef>
#include <string_view>

#include "decima/splash.h"

namespace ds2 {

// `ui` is the game's UI slot, as the title load gives it. Answers one line of JSON and writes nothing to the game. A null
// slot, an unreadable controller or values no controller has answer `"known": false`.
bool MenuStateCommand(std::string_view request, const decima::SplashUI* const* ui, char* answer, std::size_t size);

}  // namespace ds2
