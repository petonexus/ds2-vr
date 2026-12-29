#include "ds2/vehicle_load.h"

#include <windows.h>

#include <algorithm>
#include <mutex>
#include <optional>

#include "core/vehicle_bed.h"
#include "decima/hand_state.h"
#include "decima/vehicle_cargo.h"
#include "ds2/cargo_hold.h"
#include "ds2/hand_cargo_state.h"
#include "ds2/vehicle_beside.h"

namespace ds2 {

using namespace hand_cargo;

namespace {

core::Vec3 MiddleOf(const core::CargoBox& box) {
    const auto middle = (box.low + box.high) * .5f;
    return box.at + box.right * middle.x + box.forward * middle.y + box.up * middle.z;
}

}  // namespace

void FeelBedLocked(std::uint64_t now, const HandsNow& hands, std::size_t side) {
    auto& hand = g_hands[side];
    auto& bed = g_bed_hands[side];
    const auto* beside = BesideLocked(now);
    if (!beside) {
        bed = {};
        return;
    }
    const auto& frame = beside->vehicle.frame;
    bed.palm = hand.palm ? std::optional(decima::InVehicle(hands.body, *hand.palm, frame)) : std::nullopt;
    bed.reach.Feel(now, bed.palm, beside->bed, !g_holding[side]);
    // Not while the other hand holds the same piece: then that one goes on with it.
    const bool holds = g_holding[side] && bed.palm && hand.held_id != decima::kNoPiece && g_hands[1 - side].also != hand.held_id;
    std::optional<core::CargoBox> box;
    if (holds) {
        const auto piece = decima::FirstPiece(decima::HandSlot(hands.player, static_cast<int>(side), *g_hand_tables));
        box = CargoBoxIn({piece, hand.held_id, {}}, hands.body);
    }
    bed.box_at = box && core::AtBed(beside->bed, decima::InVehicle(hands.body, MiddleOf(*box), frame), bed.box_at);
    const bool fits = holds && beside->fits[side] == hand.held_id;
    bed.load.Feel(now, holds && VehicleActs() && (bed.box_at || bed.reach.at()), fits, hand.stays.has_value());
    if (bed.load.TakePulse()) hand.feel = std::max(hand.feel, CargoFeel::WouldStay);
}

bool LoadsLocked(std::size_t side) { return g_bed_hands[side].load.loads(); }

bool BedKeepsLocked(std::size_t side, std::uint64_t now) {
    return VehicleActs() && BesideLocked(now) && g_bed_hands[side].reach.keeps();
}

void LoadHeld(void* holding, std::uintptr_t player, int side, std::uint64_t id) {
    const auto vehicle = VehicleToMoveWith(GetTickCount64());
    const auto piece = decima::FirstPiece(decima::HandSlot(player, side, *g_hand_tables));
    bool loaded = false;
    // The game's release does not say whether it found room, so ask before it.
    if (vehicle && piece && decima::PieceId(piece) == id && g_fits(piece, vehicle->slot) == 0) {
        const auto before = decima::CountLoad(player, side, vehicle->slot, *g_hand_tables);
        if (before && decima::ReleaseInto(g_release, holding, player, side, id, *vehicle, *g_hand_tables))
            loaded = CountMoved(*before, decima::CountLoad(player, side, vehicle->slot, *g_hand_tables), id, true);
    }
    const std::lock_guard lock(g_lock);
    if (player != g_player) return;
    auto& hand = g_hands[side];
    if (!loaded) {
        hand.letting = Letting::Down;  // as everywhere else
        hand.refusal = "the vehicle does not take the box now";
        return;
    }
    hand.letting = Letting::No;
    hand.grab.FinishRelease();
    hand.feel = std::max(hand.feel, CargoFeel::Stowed);
    auto& bed = g_bed_hands[side];
    bed.load.Reset();
    if (bed.palm) bed.reach.Loaded(*bed.palm);
}

}  // namespace ds2
