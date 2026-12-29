// Issue 143: the boomerang in the hand, in the air and back. It leaves by the grenade's way (grenade_probe.cpp). This says when it is
// away and when it is back, by the game's own flag, and gives the hand back where that flag fails.
#pragma once

#include <cstdint>
#include <string>

#include "core/json.h"
#include "core/live.h"
#include "decima/gun_aim.h"

namespace ds2 {

void StartBoomerang(const live::Host& host);
void StopBoomerang();
// One look at the weapon that is out. True while the hand throws the boomerang as it throws a grenade, also while it flies or comes back.
// Until its trial has passed the live switch `boomerang.hand` starts at 0, and the game alone throws it.
bool BoomerangByHand(const decima::Gun& gun, decima::WeaponGrip grip, std::uint64_t now);
// What the reply of a sample says of the flight. `out`: the reply names the weapon already. If not, the hand still waits for the one in
// the air, which the game may count as put away.
void SayBoomerang(core::Json& reply, std::uint64_t now, bool out);
std::string BoomerangReport(std::uint64_t now);

}  // namespace ds2
