#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace ds2vr {

class Viewpoint;

// The player's only two input channels. No external commands or manual button pulses.
std::string PlayerInput(Viewpoint& view, std::string_view request);

// Best effort: the DLL may not be loaded yet. Subsequent pad commands can still install the hook.
void EnablePadStartRelease(Viewpoint& view);

// From now on the game sees no controller but the virtual one, whatever is plugged in.
void IgnoreRealPads();

// How many times the game has read controller zero since the hook went in (none before it did).
std::uint64_t PadPolls();

}  // namespace ds2vr
