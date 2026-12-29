#include "decima/vehicle_cargo.h"

#include <windows.h>

#include <cstddef>
#include <vector>

#include "core/pose.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

// The player's pad operator keeps the vehicles around him in a cache of its own, five at most, each as a record. It clears and fills
// the cache in its update (0xED9EB0), for as long as that byte is up.
constexpr std::size_t kPadOperator = 0x56E0, kListed = 0x50, kList = 0x60, kListCount = 0x1E0, kUpdating = 0x2510E;
constexpr std::size_t kRecordId = 0x8, kRecordEntity = 0xA0;

// Of the vehicle's entity, and of the component that carries. Its load has the same shape as the player's: DSBaggageCarrier.
constexpr std::size_t kModel = 0xC8, kCarrier = 0x5F8, kOwner = 0x48, kLoad = 0x50;
constexpr std::size_t kLoadKind = 0x10, kSlots = 0x28, kFirstSlot = 0x30, kSlotStride = 0x1D0;
constexpr std::uint8_t kMotorcycleLoad = 5, kTruckLoad = 6, kBedSlot = 0;  // EDSBaggageSlotType Default
constexpr std::int32_t kMostSlots = 256;

// Of a slot: the load it belongs to, and the named places at which the layout of this vehicle stands boxes.
constexpr std::size_t kSlotLoad = 0x08, kPlaceCount = 0xB0, kPlaces = 0xB8;
constexpr std::int32_t kMostPlaces = 128;
// DSBaggageSlotHelperLinkInfo: a name, then an OrientationHelperLink, which is a joint and a matrix whose last row is the place in it.
struct alignas(16) Place {
    std::uint32_t name;
    std::byte padding[12];
    JointId joint;
    float offset[4][4];
};
static_assert(sizeof(Place) == 0x60 && offsetof(Place, joint) == 0x10 && offsetof(Place, offset) == 0x20);

// Of the holding part of a hand: what it still has to do, and the vehicle that a put-down of the game would go to.
constexpr std::size_t kPending = 0xCC, kVehicle = 0x128, kIntoVehicle = 0x130;
constexpr std::uint8_t kStowOrPutDown = 2 | 4, kGoingDownBits = 7;

Address Pointer(Address at) noexcept {
    Address value = 0;
    return ReadMemory(at, value) ? value : 0;
}

template <typename T>
T Field(Address at, T otherwise) noexcept {
    T value{};
    return ReadMemory(at, value) ? value : otherwise;
}

// The vehicle's own bed: the first slot of that kind, as the game's release looks for it (0x1198FD0).
Address BedOf(Address load) noexcept {
    const auto count = Field<std::int32_t>(load + kSlots, 0);
    const auto first = Pointer(load + kFirstSlot);
    if (!first || count <= 0 || count > kMostSlots) return 0;
    for (std::int32_t i = 0; i < count; ++i) {
        const auto slot = first + static_cast<Address>(i) * kSlotStride;
        if (Field<std::uint8_t>(slot, 0xFF) == kBedSlot) return Pointer(slot + kSlotLoad) == load ? slot : 0;
    }
    return 0;
}

std::optional<VehicleNear> VehicleAt(Address entity, std::uint64_t id, const VehicleTables& tables) noexcept {
    const auto table = Pointer(entity);
    const bool motorcycle = table == tables.vehicles[1];
    if (!entity || (!motorcycle && table != tables.vehicles[0])) return {};
    const auto component = Pointer(entity + kCarrier);
    if (!component || Pointer(component) != tables.carrier || Pointer(component + kOwner) != entity) return {};
    const auto load = Pointer(component + kLoad);
    if (!load || Field<std::uint8_t>(load + kLoadKind, 0) != (motorcycle ? kMotorcycleLoad : kTruckLoad)) return {};
    const auto slot = BedOf(load);
    const auto frame = ReadEntityFrame(reinterpret_cast<const void*>(entity));
    if (!slot || !frame) return {};
    return VehicleNear{entity, load, slot, id, motorcycle, *frame};
}

}  // namespace

std::optional<VehicleTables> ResolveVehicleTables() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const VehicleTables tables{base + 0x324B550, base + 0x324AD70, base + 0x327DB30, base + 0x312F898, base + 0x344B558,
                               {base + 0x33AF800, base + 0x33AB6B8}};
    if (!base || !IsPrimaryTable(tables.pad, base + 0x43541B0, 0xB6C40) || !IsPrimaryTable(tables.carrier, base + 0x436E080, 0x1B0) ||
        !IsPrimaryTable(tables.model, base + 0x41F01D0, 0x3E0) || !IsPrimaryTable(tables.skeleton, base + 0x60562D0, 0xA0) ||
        !IsPrimaryTable(tables.vehicles[0], base + 0x44BDC10, 0x14A0) || !IsPrimaryTable(tables.vehicles[1], base + 0x44BAE20, 0x13E0)) return {};
    return tables;
}

std::optional<VehiclesNear> ReadVehiclesNear(std::uintptr_t player, const VehicleTables& tables) noexcept {
    const auto pad = Pointer(player ? player + kPadOperator : 0);
    std::uint32_t count = 0;
    VehiclesNear found;
    if (!pad || Pointer(pad) != tables.pad || Pointer(pad + kListed) != tables.listed || Field<std::uint8_t>(pad + kUpdating, 1) ||
        !ReadMemory(pad + kListCount, count) || count > found.all.size()) return {};
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto record = Pointer(pad + kList + i * sizeof(Address));
        const auto entity = record ? Pointer(record + kRecordEntity) : 0;
        const auto vehicle = entity ? VehicleAt(entity, Field<std::uint64_t>(record + kRecordId, 0), tables) : std::nullopt;
        if (vehicle) found.all[found.count++] = *vehicle;
    }
    if (Field<std::uint8_t>(pad + kUpdating, 1)) return {};
    return found;
}

std::optional<VehicleNear> ReadVehicle(const VehicleNear& seen, const VehicleTables& tables) noexcept {
    const auto now = seen.entity ? VehicleAt(seen.entity, seen.id, tables) : std::nullopt;
    return now && now->load == seen.load && now->slot == seen.slot && now->motorcycle == seen.motorcycle ? now : std::nullopt;
}

std::optional<core::BedBox> ReadBed(const VehicleNear& vehicle, const VehicleTables& tables) noexcept {
    std::int32_t count = 0;
    const auto model = Pointer(vehicle.entity + kModel);
    const auto places = Pointer(vehicle.slot + kPlaces);
    if (!model || Pointer(model) != tables.model || Pointer(model + kOwner) != vehicle.entity || !places ||
        !ReadMemory(vehicle.slot + kPlaceCount, count) || count <= 0 || count > kMostPlaces) return {};
    core::BedPlaces bed;
    for (std::int32_t i = 0; i < count; ++i) {
        Place place{};
        if (!ReadMemory(places + static_cast<Address>(i) * sizeof place, place)) return {};
        const core::Vec3 at{place.offset[3][0], place.offset[3][1], place.offset[3][2]};
        if (place.joint == JointId{}) bed.Add(at);  // no joint: the model itself
        else if (const auto joint = ReadModelJoint(model, tables.skeleton, place.joint)) bed.Add(core::Placed(*joint, {{}, at}).position);
    }
    return bed.box();
}

core::Vec3 InVehicle(const BodyFrame& body, core::Vec3 at, const BodyFrame& vehicle) noexcept {
    const auto from = body.right * at.x + body.forward * at.y + body.up * at.z;
    return vehicle.Point({body.position[0] + from.x, body.position[1] + from.y, body.position[2] + from.z});
}

std::optional<core::LoadCount> CountLoad(std::uintptr_t player, int side, std::uintptr_t vehicle_slot, const HandTables& tables) {
    core::LoadCount count;
    const auto add = [](std::uintptr_t slot, std::vector<std::uint64_t>& to) {
        const auto pieces = ReadSlotPieces(slot);
        if (pieces) to.insert(to.end(), pieces->ids.begin(), pieces->ids.begin() + pieces->count);
        return pieces.has_value();
    };
    if (!add(vehicle_slot, count.vehicle) || !add(HandSlot(player, side, tables), count.hand)) return {};
    // Without the harness he has no slot on his back, and that is no failed read.
    for (const auto kind : {HandSlotKind(1 - side), kBackSlot, kRightArmSlot, kLeftArmSlot, kRightWaistSlot, kLeftWaistSlot})
        if (const auto slot = PlayerSlot(player, kind, tables); slot && !add(slot, count.others)) return {};
    return count;
}

bool ReleaseInto(ReleaseHeld* release, void* holding, std::uintptr_t player, int side, std::uint64_t id, const VehicleNear& vehicle,
                 const HandTables& tables) noexcept {
    const auto at = reinterpret_cast<Address>(holding);
    if (!release || !at || !vehicle.load || id == kNoPiece || HeldPiece(holding) != id || (Field<std::uint8_t>(at, 0xFF) & kGoingDownBits) ||
        (Field<std::uint8_t>(at + kPending, 0xFF) & kStowOrPutDown) || Field<Address>(at + kVehicle, 1) != 0 ||
        Field<Address>(at + kIntoVehicle, 1) != 0) return false;
    // As in LetGoNow: the tests of 0x10D91A0 before it begins a put-down, and that the hand is in its holding state.
    const auto state = ReadHandState(player, tables);
    if (!state || !CargoStrikeReady(*state, static_cast<std::size_t>(side)) || Cuffed(*state)) return false;
    // 0x10DC9B0 reads the vehicle here, and clears it once the box is on it.
    auto* const into = reinterpret_cast<volatile Address*>(at + kIntoVehicle);
    *into = vehicle.load;
    release(holding);
    if (*into == vehicle.load) *into = 0;  // it chose the world, and a later put-down must not go to a vehicle that has driven off
    return true;
}

}  // namespace decima
