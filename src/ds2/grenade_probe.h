#pragma once

#include <string>

#include "core/json.h"
#include "core/live.h"
#include "core/throw_motion.h"
#include "decima/gun_aim.h"

namespace ds2 {

void StartGrenadeProbe(const live::Host& host);
void StopGrenadeProbe();
// Takes the hand of one arm sample and says in the reply what the game does with the grenade.
void FollowGrenade(core::Json& reply, std::uintptr_t player, const decima::Gun& gun, std::uint64_t now,
                   const std::optional<core::Pose>& aim, const std::optional<core::Swing>& swing, const std::optional<core::Pose>& grip = {});
// A sample without the grenade or its hand. A velocity already given stays for the throw it began.
void LoseGrenadeHand(std::uint64_t now);
void ClearGrenadeInput();
std::string GrenadeReport();

}  // namespace ds2
