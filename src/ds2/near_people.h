// People stay in sight however close the player comes. The game fades whatever stands at its camera, so that nothing comes
// between the camera and the player in third person. With the camera at the eyes, that takes a person away at an arm's
// length. Bypass this step for the truck and motorbike too. Vehicles can still apply their own opacity.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "core/live.h"
#include "core/pose.h"
#include "decima/ride_weapons.h"
#include "decima/view_source.h"
#include "ds2/bar_hands.h"
#include "ds2/cab_lever.h"

namespace ds2 {

void StartNearPeople(const live::Host& host);
// Whether the headset shows the world through the player's eyes now. Only then are people kept in sight.
void KeepPeopleInSight(bool on);
// On the way back after a death he looks at his own body from outside, and the game takes it away as he comes near. While `outside`
// it stays, with all that hangs from it. Call it in his own view too: from there it knows which body is his.
void KeepBodyInSight(bool outside);
void StopNearPeople();
// The eyes in the world, once per frame: the neutral view and the head in it. What he wears fades when it comes before them.
void NoteEyes(const decima::ViewFrustum& neutral, const core::Pose& head, bool folded = false);
// Where the tracked hands are, left and right, in the axes of his body. What he reaches for on an arm stays in sight.
void NoteHands(std::uint64_t now, const std::array<std::optional<core::Vec3>, 2>& palms);
void ObserveRide(const void* state, const void* player);
// Chassis and lever of the current local driver, with a confirmed truck camera.
std::optional<LocalCab> LocalTruckCab(std::uint64_t now);
// The guns on the truck or motorcycle that he drives, left and right.
std::optional<std::array<std::optional<decima::RideWeapon>, 2>> RideWeapons();
// The bike and handlebar of the current local rider, likewise. `before` is an earlier reading, whose joints need no search.
std::optional<LocalBars> LocalBikeBars(std::uint64_t now, const std::optional<LocalBars>& before);
// Snapshot of the vehicles' own opacity inputs whenever the camera fade was bypassed, and of the gloves-only option.
std::string VehicleFades();
// `people bars <n>`: the evaluations on a motorcycle after number n, with the drawn hands against its bar.
// `people`: how often a person was kept in sight, and the nearest person to the player's body in metres and degrees to the
// left of where it faces. People are noted for three seconds after each time this is asked. One line of JSON.
bool NearPeopleCommand(std::string_view request, char* answer, std::size_t size);

}  // namespace ds2
