#include "ds2/vehicle_list.h"

#include <mutex>

#include "decima/hand_state.h"
#include "decima/vehicle_cargo.h"
#include "ds2/hand_cargo_state.h"
#include "ds2/vehicle_beside.h"

namespace ds2 {

using namespace hand_cargo;

AtVehicle RightHandAtVehicle(std::uint64_t now) {
    if (!VehicleActs()) return {};
    const std::lock_guard lock(g_lock);
    if (!g_ready || !BesideLocked(now)) return {};
    const auto& reach = g_bed_hands[1].reach;
    return {reach.at(), reach.rested()};
}

std::size_t PiecesOnVehicle(std::uint64_t now, std::span<decima::WornPiece> found) {
    const auto vehicle = VehicleToMoveWith(now);
    return vehicle ? decima::PiecesInSlot(vehicle->slot, 0, found) : 0;
}

const char* TakeOffVehicle(std::uint64_t now, std::uintptr_t player, std::uintptr_t piece, std::uint64_t id) {
    const auto vehicle = VehicleToMoveWith(now);
    if (!vehicle) return "the vehicle does not stand beside him any more";
    const auto load = decima::ReadSlotPieces(vehicle->slot);
    if (!load || !load->Has(id) || decima::PieceId(piece) != id) return "the piece of the list is not on the vehicle";
    const auto slot = decima::HandSlot(player, 1, *g_hand_tables);
    const auto carrier = decima::PlayerCarrier(player, *g_hand_tables);
    if (!slot || !carrier || decima::FirstPiece(slot) || g_fits(piece, slot) != 0) return "the piece of the vehicle does not fit the hand";
    const auto before = decima::CountLoad(player, 1, vehicle->slot, *g_hand_tables);
    if (!before) return "the load of the vehicle cannot be counted";
    // With his own component the game takes the piece out of whatever carries it, and lays the rest of that load out anew.
    g_move(carrier, piece, decima::HandSlotKind(1), 1);
    return CountMoved(*before, decima::CountLoad(player, 1, vehicle->slot, *g_hand_tables), id, false) ? nullptr
                                                                                                    : "the game kept the piece on the vehicle";
}

}  // namespace ds2
