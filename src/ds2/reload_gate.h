// Takes back the game's own reload after the last round while the player's fit asks for manual reloading.
#pragma once

#include <cstdint>

#include "core/live.h"
#include "decima/gun_aim.h"

namespace ds2 {

void StartReloadGate(const live::Host& host, const decima::GunTables& tables);
void StopReloadGate();
std::uint64_t RefusedReloads();  // automatic requests taken back since the mod started

}  // namespace ds2
