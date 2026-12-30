#include "decima/gun_magazine.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <type_traits>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr std::size_t kBehaviorOwner = 0x50, kBehaviorResource = 0x30, kMagazineResource = 0x30, kMagazinePart = 0x59C;
constexpr std::size_t kSlots = 0x550, kSlotStride = 0x20, kSlotCount = 0x590, kAmmoCounts = 0x624;
constexpr std::size_t kAmmoMode = 0x5B0, kAmmoParameter = 8, kCapacity = 0xD8, kInfinite = 0x154;
constexpr std::size_t kModes = 0x2190, kMode = 0x21CC, kBehavior = 0x21C0, kParameters = 0x2180, kHandJoint = 0x1B6;
constexpr std::size_t kHandleToEntity = 0x20, kOwner = 0x3D0, kOwnerBehavior = 0x3D8, kSlotIndex = 0x3E0, kMotion = 0x3A0;
constexpr std::size_t kEntityFlags = 0x98, kEntityPosition = 0xE8, kGunJoint = 0xE8;
constexpr std::size_t kMover = 0xC0, kPendingParent = 0x350, kMoverLink = 0xD0;
constexpr std::uint64_t kVisible = 2;
constexpr std::uint32_t kAttached = 2;  // of a loose magazine's motion
constexpr std::size_t kResourceTable = 0x33B10E0, kGunBehavior = 0x33CA7E0, kDrumBehavior = 0x33CBEE8;
constexpr std::size_t kMakeSlot = 40, kTakeBackSlot = 41, kUpdateSlot = 32, kLoadSlot = 67;
constexpr double kAtGun = 1.0;  // metres between the origin of a gun and that of its magazine, with room to spare

Address Pointer(Address at) noexcept {
    Address value = 0;
    return ReadMemory(at, value) ? value : 0;
}

// A joint is named by 16 bytes; all zero names none.
bool NamesJoint(Address at) noexcept {
    std::array<std::uint64_t, 2> id{};
    return ReadMemory(at, id) && (id[0] || id[1]);
}

std::optional<std::array<double, 3>> Position(Address entity) noexcept {
    std::array<double, 3> at{};
    if (!ReadMemory(entity + kEntityPosition, at) || !std::isfinite(at[0] + at[1] + at[2])) return {};
    return at;
}

// Whether a behaviour is made from a resource that has a loose magazine.
bool NamesMagazine(Address behavior) noexcept {
    const auto resource = Pointer(behavior + kBehaviorResource);
    const auto magazine = resource ? Pointer(resource + kMagazineResource) : 0;
    return magazine && Pointer(magazine) == reinterpret_cast<Address>(GetModuleHandleW(nullptr)) + kResourceTable;
}

// Both loose magazines, or neither. Nothing when something is there that this gun did not make.
std::optional<std::array<Address, 2>> Loose(Address weapon, Address behavior, const GunAmmoTables& types) noexcept {
    std::uint32_t count = 0;
    if (!ReadMemory(behavior + kSlotCount, count)) return {};
    std::array<Address, 2> found{};
    if (!count) return found;
    if (count != found.size()) return {};
    for (std::size_t i = 0; i < found.size(); ++i) {
        const auto handle = Pointer(behavior + kSlots + i * kSlotStride);
        const auto entity = handle > kHandleToEntity ? handle - kHandleToEntity : 0;
        std::uint32_t slot = 2;
        if (!entity || Pointer(entity) != types.magazine || Pointer(entity + kOwner) != weapon ||
            Pointer(entity + kOwnerBehavior) != behavior || !ReadMemory(entity + kSlotIndex, slot) || slot != i) return {};
        found[i] = entity;
    }
    return found;
}

// How the game links a mover to a joint: the joint's name, and an offset whose rows are the axes and the place in the joint's own.
struct JointLink {
    std::array<std::uint64_t, 2> joint;
    std::array<std::array<float, 4>, 4> offset;
};
static_assert(sizeof(JointLink) == 80);

void* Object(Address at) noexcept { return reinterpret_cast<void*>(at); }

}  // namespace

std::optional<MagazineTables> ResolveMagazineTables(void* (*find)(void*, const Signature&), void* context) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto ammo = ResolveGunAmmoTables();
    if (!base || !ammo) return {};
    MagazineTables tables{*ammo, base + kResourceTable, {}};
    if (!IsPrimaryTable(tables.resource, base + 0x44BF8A0, 0x108)) return {};
    const auto place = [&](auto& call, const Signature& signature) {
        call = reinterpret_cast<std::remove_reference_t<decltype(call)>>(find(context, signature));
        return call != nullptr;
    };
    auto& calls = tables.calls;
    if (!place(calls.make, kMakeMagazines) || !place(calls.take_back, kTakeMagazines) || !place(calls.seat, kSeatMagazine) ||
        !place(calls.drop, kDropMagazine) || !place(calls.hold, kHoldMagazine) || !place(calls.link, kLinkToJoint) ||
        !place(calls.show, kShowMagazine) ||
        !place(calls.part, kShowGunPart) || !place(calls.load, kLoadGun)) return {};
    const auto names = [](Address table, std::size_t slot, auto call) {
        return Pointer(table + slot * sizeof(Address)) == reinterpret_cast<Address>(call);
    };
    if (!names(ammo->weapon, kMakeSlot, calls.make) || !names(ammo->weapon, kTakeBackSlot, calls.take_back)) return {};
    // A gun that loads in another way keeps the game's own reload.
    const auto update = find(context, kGunUpdate);
    calls.load_drum = reinterpret_cast<decltype(calls.load_drum)>(find(context, kLoadDrum));
    for (auto& behavior : tables.ammo.behaviors) {
        const bool known = names(behavior, kUpdateSlot, update);
        if (known && behavior == base + kDrumBehavior && calls.load_drum && names(behavior, kLoadSlot, calls.load_drum)) tables.drum = behavior;
        if (!known || !names(behavior, kLoadSlot, calls.load)) behavior = 0;
    }
    return tables;
}

std::optional<GunMagazine> ReadGunMagazine(const void* behaviour, const Gun& gun, const MagazineTables& tables) noexcept {
    const auto behavior = reinterpret_cast<Address>(behaviour);
    const auto table = behavior ? Pointer(behavior) : 0;
    const bool drum = table && table == tables.drum;
    if (!table || (!drum && std::ranges::find(tables.ammo.behaviors, table) == tables.ammo.behaviors.end()) ||
        Pointer(behavior + kBehaviorOwner) != gun.weapon || Pointer(gun.weapon) != tables.ammo.weapon ||
        Pointer(gun.weapon + kBehavior) != behavior) return {};
    // The game loads the mode in use. Another one is another gun for a moment, until it has become the one in use.
    std::uint32_t mode = 0;
    if (!ReadMemory(gun.weapon + kMode, mode) || mode > 1 || Pointer(gun.weapon + kModes + mode * sizeof(Address)) != behavior) return {};

    const auto resource = Pointer(behavior + kBehaviorResource);
    const auto magazine = resource ? Pointer(resource + kMagazineResource) : 0;
    const auto parameters = Pointer(gun.weapon + kParameters);
    GunMagazine read{gun.weapon, behavior, parameters + kHandJoint, -1, 0, 0, false, false, false};
    if (drum) read.drum = true;
    else if (!magazine || Pointer(magazine) != tables.resource || !NamesJoint(magazine + kGunJoint) || !parameters ||
        !NamesJoint(read.joint) || !ReadMemory(behavior + kMagazinePart, read.part) || read.part < 0) return {};

    const auto ammo = Pointer(behavior + kAmmoMode);
    const auto rules = ammo ? Pointer(ammo + kAmmoParameter) : 0;
    std::array<std::uint32_t, 2> counts{};
    std::uint32_t capacity = 0;
    std::array<std::uint8_t, 2> infinite{};
    if (!rules || Pointer(rules) != tables.ammo.parameters || !ReadMemory(behavior + kAmmoCounts, counts) ||
        !ReadMemory(rules + kCapacity, capacity) || !ReadMemory(rules + kInfinite, infinite) || !capacity || counts[0] > capacity ||
        infinite[0] > 1 || infinite[1] > 1) return {};
    read.loaded = counts[0];
    read.reserve = counts[1];
    read.dry = !counts[0] && !infinite[0];
    read.spare = counts[0] || counts[1] || infinite[1];
    read.full = counts[0] == capacity;

    if (drum) return read;
    read.gun_joint = magazine + kGunJoint;
    const auto loose = Loose(gun.weapon, behavior, tables.ammo);
    if (!loose) return {};
    read.loose = *loose;
    if (read.loose[0]) {
        const auto piece = Position(read.loose[0]), at = Position(gun.weapon);
        read.at_gun = piece && at && std::hypot((*piece)[0] - (*at)[0], (*piece)[1] - (*at)[1], (*piece)[2] - (*at)[2]) <= kAtGun;
    }
    return read;
}

bool InUse(const GunMagazine& gun) noexcept { return gun.behavior && Pointer(gun.weapon + kBehavior) == gun.behavior; }

bool LoadsByHand(std::uintptr_t weapon) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto behavior = Pointer(weapon + kBehavior);
    const auto table = behavior ? Pointer(behavior) : 0;
    return table && (table == base + kDrumBehavior || (table == base + kGunBehavior && NamesMagazine(behavior)));
}

bool SecondModeWithoutMagazine(std::uintptr_t weapon) noexcept {
    std::uint32_t mode = 0;
    if (!ReadMemory(weapon + kMode, mode) || mode != 1) return false;
    const auto behavior = Pointer(weapon + kBehavior);
    return !behavior || !NamesMagazine(behavior);
}

std::optional<LooseMagazine> ReadLooseMagazine(std::uintptr_t magazine) noexcept {
    LooseMagazine read;
    std::uint64_t flags = 0;
    const auto position = magazine ? Position(magazine) : std::nullopt;
    if (!position || !ReadMemory(magazine + kEntityFlags, flags) || !ReadMemory(magazine + kMotion, read.motion)) return {};
    read.visible = flags & kVisible;
    read.position = *position;
    return read;
}

bool OnMagazineJoint(const GunMagazine& gun, bool in_hand) noexcept {
    if (gun.drum || (!in_hand && !gun.at_gun) || !InUse(gun)) return false;
    const auto entity = gun.loose[in_hand ? 1 : 0];
    const auto piece = ReadLooseMagazine(entity);
    if (!piece || !piece->visible || piece->motion != kAttached) return false;
    const auto name = in_hand ? gun.joint : gun.gun_joint;
    const auto mover = Pointer(entity + kMover);
    Address pending = 0;
    std::array<std::uint64_t, 2> wanted{}, current{};
    return name && mover && ReadMemory(entity + kPendingParent, pending) && !pending &&
           ReadMemory(name, wanted) && (wanted[0] || wanted[1]) && ReadMemory(mover + kMoverLink, current) && current == wanted;
}

bool LoosenMagazine(const GunMagazine& gun, const MagazineTables& tables) {
    tables.calls.make(Object(gun.weapon));
    const auto loose = Loose(gun.weapon, gun.behavior, tables.ammo);
    if (!loose || !(*loose)[0]) {
        tables.calls.take_back(Object(gun.weapon));
        return false;
    }
    tables.calls.seat(Object((*loose)[0]));
    return true;
}

void DropMagazine(const GunMagazine& gun, const MagazineTables& tables) {
    if (gun.loose[0]) tables.calls.drop(Object(gun.loose[0]));
}

void TakeMagazine(const GunMagazine& gun, std::uintptr_t player, const MagazineTables& tables) {
    if (gun.loose[1] && player) tables.calls.hold(Object(gun.loose[1]), Object(player), Object(gun.joint));
}

bool PlaceMagazine(const GunMagazine& gun, const core::Pose& place, const MagazineTables& tables) noexcept {
    const auto piece = gun.loose[1];
    std::uint32_t motion = 0;
    Address pending = 0;
    JointLink link{}, now{};
    const auto mover = piece ? Pointer(piece + kMover) : 0;
    // The game attaches it in its own time. Only a mover that already follows the very joint the weapon names is touched.
    if (!mover || !ReadMemory(piece + kMotion, motion) || motion != kAttached || !ReadMemory(piece + kPendingParent, pending) || pending ||
        !ReadMemory(gun.joint, link.joint) || !ReadMemory(mover + kMoverLink, now) || now.joint != link.joint) return false;
    const auto row = [](core::Vec3 v, float w) { return std::array{v.x, v.y, v.z, w}; };
    link.offset = {row(core::Rotate(place.orientation, {1, 0, 0}), 0), row(core::Rotate(place.orientation, {0, 1, 0}), 0),
                   row(core::Rotate(place.orientation, {0, 0, 1}), 0), row(place.position, 1)};
    tables.calls.link(Object(mover), &link);
    return true;
}

void PutMagazineAway(const GunMagazine& gun, const MagazineTables& tables) {
    if (!gun.loose[1]) return;
    tables.calls.show(Object(gun.loose[1]), true);
    tables.calls.part(Object(gun.weapon), gun.part, false);  // hiding the loose one shows the gun's own again
}

void SeatMagazine(const GunMagazine& gun, const MagazineTables& tables) {
    if (gun.drum) {
        if (!gun.full) tables.calls.load_drum(Object(gun.behavior));
        return;
    }
    if (gun.loose[1]) tables.calls.seat(Object(gun.loose[1]));
    if (!gun.full) tables.calls.load(Object(gun.behavior));
    tables.calls.take_back(Object(gun.weapon));
}

void RestoreMagazine(const GunMagazine& gun, const MagazineTables& tables) {
    if (!gun.drum) tables.calls.take_back(Object(gun.weapon));
}

}  // namespace decima
