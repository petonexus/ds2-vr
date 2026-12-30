// The gun's own magazine in a reload by hand: it falls when the gun runs dry or on B, a fresh one goes into the left hand and
// from there into the gun, and the gun waits for its bolt. The game makes, moves and removes the pieces and counts the rounds.
// A gun without such a magazine, and one that fails a check, keeps the reload that the game plays by itself.
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "core/hand_magazine.h"
#include "core/json.h"
#include "core/live.h"
#include "core/magazine_fit.h"
#include "decima/arm_pose.h"
#include "decima/gun_aim.h"

namespace ds2 {

void StartHandMagazine(const live::Host& host, const decima::GunTables& tables);
void StopHandMagazine();

// At each update of the player's inventory, which the game makes whatever is in the hand and whether the headset is on or not:
// once the game's camera is its own again, the guns get back the optics that the headset did without.
void ReturnOptics(std::uintptr_t player);

// For the reply to a sample of the hands, with the gun that they hold: "own_magazine", where it is, and "spare", whether the hip
// has one to give. Neither for a gun that keeps the game's reload. It also says that hands are there to reload.
// True while the bolt waits to be pulled, so a hand that closes on it is not there to support the gun.
bool DescribeHandMagazine(core::Json& reply, std::uintptr_t gun);
bool MagazineAway();  // the gun described last waits for its magazine or its bolt, so for the hands
void ForgetMagazineMount();
std::optional<core::MagazineReading> MagazineInBody(std::uintptr_t gun, const decima::BodyFrame& body);

// `gun magazine drop|take|back|seat|bolt`: what the hands did. `gun magazine`: where the pieces are, for a trial.
bool HandMagazineCommand(std::string_view request, char* answer, std::size_t size);

}  // namespace ds2
