// Puts the VR session into the game: "vr on" until "vr off", across menus, loading screens and new versions of the mod.
#pragma once

#include <cstddef>
#include <string_view>

#include "core/live.h"

namespace ds2 {

// `command` answers the mod's other commands; the session sends them from its own thread.
using ModCommand = bool (*)(const char* request, char* answer, std::size_t size);

void StartVr(const live::Host& host, ModCommand command);  // goes on where the version before it stopped
void StopVr();
void SampleVrContext();  // once per frame of the game
// vr on|off|status, and rest|wake for the host around a change of version, and the panel's commands. Call it without any lock
// that `command` takes.
bool VrCommand(std::string_view request, char* answer, std::size_t size);

}  // namespace ds2
