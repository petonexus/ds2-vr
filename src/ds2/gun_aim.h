// The player's bullets follow the gun in the tracked hand. The game aims each one at a point that its reticle picks from the
// camera, so a gun drawn in the hand would shoot where the head looks. With the right hand tracked, the bullet of the
// player's own gun leaves along its barrel instead.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "core/gear_list.h"
#include "core/gun_events.h"
#include "core/live.h"
#include "decima/gun_aim.h"
#include "ds2/gun_trace.h"
#include "ds2/hand_cargo.h"

namespace ds2 {

// Once the tracked hands begin to move the body. Without the bullet as this build has it, it logs and does nothing.
void StartGunAim(const live::Host& host);
void StopGunAim();
// On the headset thread, for the same aimed weapon as the current hand report.
std::optional<MuzzleReading> CurrentMuzzle(std::uint16_t model);
// The barrel in the same axes for as long as that gun is in the tracked hand, also while the game tells no muzzle: it asks for none
// once it looks through a scope of its own.
std::optional<core::BarrelLine> ScopedBarrel(std::uint16_t model);
// Whether the game held the barrel of this gun along the thumb of the right hand when it last aimed it with that hand alone, as
// it does with a heavy machine gun, and not along the knuckles. Nothing before it has.
std::optional<bool> BarrelAlongThumb(std::uint16_t model);
// Where the barrel of this gun is, in the axes of the right grip that holds it, once the game has aimed it.
std::optional<core::BarrelLine> BarrelInHand(std::uint16_t model);
// Exchange wrist choices with the game thread. The headset never reads or writes the inventory.
std::optional<core::GearList> WristGear(core::GearAction action, unsigned slot, std::uint64_t now);

// After each update in which the tracked hands posed the player's model: whose hand it is, and whether the right one drives.
void FeelGunAim(std::uint64_t now, const HandsNow& hands, const GunGrip& grip);
// `gun`: the player's gun now, how many bullets were described and how many followed the barrel, and the last of those:
// where it began and its speed, and where it went, in degrees to the left and up in the axes of the body, with where the
// reticle would have sent it and the angle between the two. `gun ammo`: a paired read of the selected native gun.
bool GunAimCommand(std::string_view request, char* answer, std::size_t size);
// The bullets the player's own gun has sent since the tracked hands first posed the body in this run of the mod, whatever the
// hands do since; and that gun now, or nothing.
std::uint64_t PlayersShots();
core::GunEvents RecentShots();
std::optional<decima::Gun> PlayersGunNow();
// The same while the tracked right hand carries it, which is when its shots leave along the barrel.
std::optional<decima::Gun> GunInTrackedHand(std::uint64_t now);
// Read on a fresh tracked pull or at a confirmed shot. Never estimate the rounds of a changed gun.
std::optional<std::uint16_t> LoadedForHaptics(std::uintptr_t weapon, bool after_shot);

}  // namespace ds2
