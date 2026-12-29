#pragma once

#include <cstdint>
#include <string>

namespace ds2vr {

// At startup, keep the game on the XInput path shared by the VR hands and physical pads.
// This affects new Windows.Gaming.Input requests in this process until exit.
bool PreferXInput(std::string& why);
std::uint64_t BlockedGamepadRequests();

}  // namespace ds2vr
