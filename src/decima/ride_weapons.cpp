#include "decima/ride_weapons.h"

#include <windows.h>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr std::size_t kParts = 0xDA8;  // of the vehicle: ten pointers, the guns first, left then right (0x1F55840, 0x1F5942E)
constexpr Address kPartsTable = 0x33AE078, kDriverTable = 0x325E2A0;  // DSVehicleWeaponParts and the driver, RVA
constexpr std::size_t kWeaponId = 0x2188, kBehaviour = 0x21C0, kDue = 0x2F8, kLoaded = 0x624;

Address At(Address address) noexcept {
    Address value = 0;
    return address && ReadMemory(address, value) ? value : 0;
}

std::optional<RideWeapon> Gun(Address part, Address ride, Address table) noexcept {
    RideWeapon gun;
    std::uint8_t aimed = 0;
    if (!part || At(part) != table || At(part + 0x10) != ride || !ReadMemory(part + 0xC, gun.kind) || !ReadMemory(part + 0x128, gun.state) ||
        gun.state > 4 || !ReadMemory(part + 0x178, aimed)) return {};
    gun.aimed = aimed != 0;
    const auto weapon = At(part + 0x118);
    const auto behaviour = weapon && ReadMemory(weapon + kWeaponId, gun.model) ? At(weapon + kBehaviour) : 0;
    std::uint32_t loaded = 0;
    if (behaviour && At(behaviour + 0x50) == weapon && ReadMemory(behaviour + kDue, gun.due) && ReadMemory(behaviour + kLoaded, loaded))
        gun.loaded = loaded;
    return gun;
}

}  // namespace

std::optional<std::array<std::optional<RideWeapon>, 2>> ReadRideWeapons(const DrivenSample& local, const PeoplesMovers& movers) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto ride = reinterpret_cast<Address>(local.entity);
    const auto expected = movers.vehicles[local.bike ? 1 : 0];
    if (!ride || !expected || At(ride) != expected || !local.driver || At(ride + 0x5C0) != local.driver || At(local.driver) != base + kDriverTable ||
        At(local.driver + 0x30) != ride) return {};
    std::array<std::optional<RideWeapon>, 2> guns;
    for (std::size_t side = 0; side < guns.size(); ++side) guns[side] = Gun(At(ride + kParts + side * sizeof(Address)), ride, base + kPartsTable);
    return guns;
}

}  // namespace decima
