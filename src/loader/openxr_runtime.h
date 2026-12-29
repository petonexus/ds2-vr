// Which OpenXR runtime this PC has, as the OpenXR loader itself looks for it.
#pragma once

#include <filesystem>

namespace ds2vr {

bool NormalIntegrity();  // not elevated
std::filesystem::path MachineRuntime();  // the one that every program uses; empty without one
// The one a player's session opens: XR_RUNTIME_JSON when it names one, which OpenXR ignores for an elevated process, else
// the machine's. Empty when that is no file.
std::filesystem::path PlayerRuntime();

}  // namespace ds2vr
