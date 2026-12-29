#pragma once

#include <string_view>

#include "core/live.h"

namespace ds2 {
bool ArmProbeCommand(const live::Host& host, std::string_view request, char* answer, std::size_t size);
void StopArmProbe();
// Whether the tracked left hand holds the drawn gun, as the arms pose it now: for the gun's kick in that hand too.
bool LeftHandOnGun();
}  // namespace ds2
