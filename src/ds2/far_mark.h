// The game's own marker at the center of the gaze, from Look far, the walking compass or the full vehicle visor.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/far_mark.h"
#include "core/pose.h"
#include "core/rumble.h"
#include "core/scope_view.h"

namespace live { struct Host; }

namespace ds2 {

void StartFarMark(const live::Host& host, std::uintptr_t first_person);
// On the game's thread, after its first-person module chose the camera. `ours` is whether the mod has the view.
void OfferFarMark(void* module, bool ours) noexcept;
// On the session's thread, once per frame: whether the circle is open from the wheel, and what X would do now.
core::MarkOffer FarMarkOffer(bool open, std::uint64_t now);
// Only the full ear display requests a ride marker. Require a fresh gaze hit and a current, exclusive tap offer.
void AimRideMark(bool open, std::uint64_t now);
bool RideMarkReady(std::uint64_t now);
bool RideMarkOwnsExit(const void* player, std::uint64_t now);
// Walking only. Aim while the full compass is visible, tap only with a live hit and exclusive offer.
void AimCompassMark(bool open, std::uint64_t now);
bool CompassMarkOpen(std::uint64_t now);
bool TapCompassMark(bool first);
core::Tick CompassFeedback(std::uint64_t now);
// Where the marks of the world stand in the circle whose picture looks from `gaze`, in the room. `to`: from the frame of the grips to the
// room (BodyFeed::GripsToTracking). The game draws none of them in the mod's view, so one that he has just made was not to be seen (his
// 48:36 to 48:49 in S014). None while the circle is shut, without either pose, or with the live switch `mark.circle` at 0.
core::scope::Marks MarksInCircle(const std::optional<core::Pose>& gaze, const std::optional<core::Pose>& to, std::uint64_t now);
void NoteFarMark();  // the mod pressed X for it
// "farmark" says all of it. "farmark off" gives the trigger back to closing the circle, as before, and "farmark on" takes it again.
bool FarMarkCommand(const char* request, char* answer, std::size_t size);

}  // namespace ds2
