// The sign in the dark after a defeat (core/dark_sign.h), over the flat screen that is black then.
#pragma once

#include <array>
#include <cstdint>

#include "core/eyes.h"
#include "core/rumble.h"
#include "core/ui_language.h"
#include "xr/session.h"

namespace render { class GpuWork; }

namespace ds2 {

class AmmoPanel;

// Once per session frame, on its thread and before the overlays are placed: looks at the game's states, and gives each hand its beat.
std::array<core::Tick, 2> DarkTicks(bool on, std::uint64_t now);
// `pen` draws the rounds of a gun, and a player who is down has none up. Leaves the overlay as it is when there is no sign.
void PlaceDarkSign(xr::Overlay& overlay, render::GpuWork& gpu, AmmoPanel& pen, bool flat, const core::EyePair& eyes,
                   core::UiLanguage language, std::uint64_t now);
std::uint64_t DarkFrames();  // of the headset that showed it

}  // namespace ds2
