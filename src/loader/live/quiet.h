// A served game that is polite: no sound, and no need for the front. The owner asks for it with DS2VR_QUIET=1.
#pragma once

#include <string>

#include "loader/log.h"

namespace ds2vr {

// From now on every buffer this process gives the audio engine counts as silence. False, with the reason, when the
// engine's code cannot be found or changed. Calling it again does nothing.
bool Silence(std::string& why);

// A game that is not in front stops reading its controller. From now on the window of this process is never told that it
// lost the front (WM_NCACTIVATE 0 reaches it as 1; WM_ACTIVATE 0, WM_KILLFOCUS and WM_ACTIVATEAPP 0 do not reach it), and
// it is told that it has the front, as the system tells a window that gets it, whenever the controller is not read. The
// foreground window, the cursor and every other process are left alone. Calling it again does nothing.
void KeepActive(Log& log);

// The person at the PC may hold a controller. The game would read that one through Windows.Gaming.Input and stop asking
// XInput, where the virtual one is. From now on this process has no Windows.Gaming.Input, and XInput has only the virtual
// controller. False, with the reason, when it could not be taken away.
bool OnlyVirtualPad(std::string& why);

// All of the above, without the silence in a headset session, when the environment asks for it, and say in the log what came of each.
void KeepQuiet(Log& log);

}  // namespace ds2vr
