// The cargo of a truck or a motorcycle near the player: which vehicle it is, where on it boxes stand, what lies there, and the way
// of a box from his hand onto it. The reads may come from any thread, the release only from the game's own.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "core/load_count.h"
#include "core/vehicle_bed.h"
#include "decima/arm_pose.h"
#include "decima/hand_cargo.h"
#include "decima/hand_state.h"

namespace decima {

struct VehicleTables {
    std::uintptr_t pad, listed, carrier, model, skeleton;
    std::array<std::uintptr_t, 2> vehicles;  // a truck, a motorcycle
};
// Only in the build whose types these are.
std::optional<VehicleTables> ResolveVehicleTables() noexcept;

struct VehicleNear {
    std::uintptr_t entity = 0;
    std::uintptr_t load = 0;  // what carries its cargo, as the game's release of a held piece takes it. Not the component of it
    std::uintptr_t slot = 0;  // its bed or its rack
    std::uint64_t id = 0;
    bool motorcycle = false;
    BodyFrame frame{};        // its axes in the world: right, ahead, up
};
struct VehiclesNear {
    std::array<VehicleNear, 5> all{};
    std::size_t count = 0;
};
// The vehicles that the game lists around the player for its buttons, no farther than 16 m. Nothing while it fills that list anew.
std::optional<VehiclesNear> ReadVehiclesNear(std::uintptr_t player, const VehicleTables& tables) noexcept;
// Whether it is still the same vehicle with the same load. Its frame is read anew.
std::optional<VehicleNear> ReadVehicle(const VehicleNear& seen, const VehicleTables& tables) noexcept;

// The bed or the rack in the vehicle's own axes, from the places at which the game stands boxes on it. They do not move on a parked
// vehicle, so once for each is enough: it looks up every joint by its name.
std::optional<core::BedBox> ReadBed(const VehicleNear& vehicle, const VehicleTables& tables) noexcept;
// A point near the player, given in the axes of his body, in those of the vehicle. With the two exchanged, the way back.
core::Vec3 InVehicle(const BodyFrame& body, core::Vec3 at, const BodyFrame& vehicle) noexcept;

// Every piece by its number: on this vehicle, in this hand, and elsewhere on him. Nothing when one of them cannot be read whole.
std::optional<core::LoadCount> CountLoad(std::uintptr_t player, int side, std::uintptr_t vehicle_slot, const HandTables& tables);

// The game's own release of a held piece, onto this vehicle in place of the world. It looks once more whether the piece fits, moves it,
// tells the missions, and ends the hold. As with LetGoNow, only on the game's thread and before the update of this holding part.
// False when the hand is busy with something else, and nothing has happened then. After true, count.
bool ReleaseInto(ReleaseHeld* release, void* holding, std::uintptr_t player, int side, std::uint64_t id, const VehicleNear& vehicle,
                 const HandTables& tables) noexcept;

}  // namespace decima
