// The truck or the motorcycle that stands beside him, for a hand that loads a box onto it (issue 145, vehicle_load.h) or takes one off
// (issue 156, vehicle_list.h). A mistake here could lose cargo, so both stay behind the live number `cargo.vehicle`: 0, its start,
// reads nothing. 1 looks and reports. 2 also moves boxes.
//
// Every move is counted: all pieces on the vehicle, in the hand and elsewhere on him, by their numbers, before and after. When more
// than the one piece has changed, the log says so and nothing moves again until the game is opened anew.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "core/live.h"
#include "core/load_count.h"
#include "core/vehicle_bed.h"
#include "decima/hand_cargo.h"
#include "decima/vehicle_cargo.h"

namespace ds2 {

struct HandsNow;

void StartVehicleCargo(const live::Host& host);
// On the game's thread, from the updates of the hands: every tenth of a second, which vehicle he stands beside, and whether it has
// room for what each hand holds.
void SeeVehicle(std::uint64_t now);
// Whether boxes may move: the number is 2, and no count has failed.
bool VehicleActs();

struct Beside {
    std::uint64_t at = 0;  // the tick of this look
    decima::VehicleNear vehicle{};
    core::BedBox bed{};
    std::array<std::uint64_t, 2> fits{decima::kNoPiece, decima::kNoPiece};  // the held pieces that it takes, left and right
};
struct BedHand {
    std::optional<core::Vec3> palm;  // in the vehicle's axes
    core::BedReach reach;
    core::BedLoad load;
    bool box_at = false;  // the middle of the held box is at the bed, though the palm may not be
};
// These three are read and written under the lock of the cargo hands.
inline std::array<BedHand, 2> g_bed_hands;
inline std::uint64_t g_loaded = 0, g_unloaded = 0;  // for the report
const Beside* BesideLocked(std::uint64_t now);
std::string VehicleReportLocked(std::uint64_t now);  // as JSON, null while nothing is read

// On the game's thread, without the lock: the vehicle of the last look, if it is still the same one with the same load.
std::optional<decima::VehicleNear> VehicleToMoveWith(std::uint64_t now);
// After a move that the game was asked for. True when this piece alone has changed sides. A line in the log says what happened, and a
// count that does not add up ends all moves of this session.
bool CountMoved(const core::LoadCount& before, const std::optional<core::LoadCount>& after, std::uint64_t id, bool onto_vehicle);

}  // namespace ds2
