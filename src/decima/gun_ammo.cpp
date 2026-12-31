#include "decima/gun_ammo.h"

#include <windows.h>

#include <algorithm>

#include "decima/ammo_reserve.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr std::size_t kBehavior = 0x21C0, kBehaviorOwner = 0x50, kAmmoMode = 0x5B0, kAmmoParameter = 8;
constexpr std::size_t kStoredRounds = 0x2F8, kAmmoCounts = 0x624, kCapacity = 0xD8, kInfiniteMagazine = 0x154;
constexpr std::size_t kMagazineSlots = 0x550, kMagazineSlotStride = 0x20, kMagazineCount = 0x590;
constexpr std::size_t kMagazineOwner = 0x3D0, kMagazineBehavior = 0x3D8, kHandleToEntity = 0x20;
constexpr std::size_t kConsumeSlot = 81, kReloadSlot = 82;
constexpr Address kConsumeRva = 0x202AA60, kReloadRva = 0x202AB90, kMagazineLookupRva = 0x1FAA8F9;

Address AmmoPointer(Address at) noexcept {
    Address pointer = 0;
    return ReadMemory(at, pointer) ? pointer : 0;
}

struct AmmoReading {
    Address behavior;
    std::array<Address, 2> magazine_handles{};
    GunAmmo ammo;
    bool operator==(const AmmoReading&) const = default;
};

// Whatever its class, a weapon that counts with the gun's own two functions keeps its rounds at the same place.
bool CountsAsGuns(Address table, const GunAmmoTables& types) noexcept {
    for (const auto slot : {kConsumeSlot, kReloadSlot}) {
        const auto known = AmmoPointer(types.behaviors[0] + slot * sizeof(Address));
        if (!known || AmmoPointer(table + slot * sizeof(Address)) != known) return false;
    }
    return true;
}

std::optional<AmmoReading> ReadOnce(const Gun& gun, const GunAmmoTables& types, bool any_class) noexcept {
    if (!types.weapon || !types.parameters || !types.magazine || !gun.id || gun.state < 1 || gun.state > 8 ||
        AmmoPointer(gun.weapon) != types.weapon) return {};
    const auto behavior = AmmoPointer(gun.weapon + kBehavior);
    const auto table = behavior ? AmmoPointer(behavior) : 0;
    if (!table || !(any_class ? CountsAsGuns(table, types) : std::ranges::find(types.behaviors, table) != types.behaviors.end()) ||
        AmmoPointer(behavior + kBehaviorOwner) != gun.weapon) return {};
    const auto mode = AmmoPointer(behavior + kAmmoMode);
    const auto parameters = mode ? AmmoPointer(mode + kAmmoParameter) : 0;
    if (!parameters || AmmoPointer(parameters) != types.parameters) return {};

    std::array<std::uint32_t, 2> counts;
    std::uint32_t capacity;
    std::array<std::uint8_t, 2> infinite;
    if (!ReadMemory(behavior + kAmmoCounts, counts) || !ReadMemory(parameters + kCapacity, capacity) ||
        !ReadMemory(parameters + kInfiniteMagazine, infinite) || !capacity || counts[0] > capacity ||
        infinite[0] > 1 || infinite[1] > 1) return {};

    AmmoReading result{behavior, {}, {gun.weapon, gun.id, gun.state, counts[0], counts[1], capacity,
                                                       !infinite[0], !infinite[1], {}, {}, mode, parameters}};
    std::uint32_t count;
    if (!ReadMemory(behavior + kMagazineCount, count) || count > result.ammo.magazine.size()) return result;
    result.ammo.magazine_count = count;
    result.ammo.magazine = {false, false};
    for (std::size_t i = 0; i < count; ++i) {
        auto& handle = result.magazine_handles[i];
        result.ammo.magazine[i].reset();
        if (!ReadMemory(behavior + kMagazineSlots + i * kMagazineSlotStride, handle)) continue;
        if (!handle) result.ammo.magazine[i] = false;
        else if (handle >= kHandleToEntity) {
            const auto entity = handle - kHandleToEntity;
            if (AmmoPointer(entity) == types.magazine && AmmoPointer(entity + kMagazineOwner) == gun.weapon &&
                AmmoPointer(entity + kMagazineBehavior) == behavior) result.ammo.magazine[i] = true;
        }
    }
    return result;
}

bool AmmoCodeMatches(Address at, const auto& expected) noexcept {
    auto found = expected;
    return ReadMemory(at, found) && found == expected;
}

bool WritableCount(Address address) noexcept {
    MEMORY_BASIC_INFORMATION region{};
    if (address % alignof(LONG) || !VirtualQuery(reinterpret_cast<const void*>(address), &region, sizeof region) ||
        region.State != MEM_COMMIT || region.Type != MEM_PRIVATE || region.Protect != PAGE_READWRITE) return false;
    const auto offset = address - reinterpret_cast<Address>(region.BaseAddress);
    return region.RegionSize >= sizeof(LONG) && offset <= region.RegionSize - sizeof(LONG);
}

bool SetCount(Address at, std::uint32_t was, std::uint32_t rounds) noexcept {
    __try {
        const auto field = reinterpret_cast<volatile LONG*>(at);
        return InterlockedCompareExchange(field, static_cast<LONG>(rounds), static_cast<LONG>(was)) == static_cast<LONG>(was);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION || GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR
                    ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

}  // namespace

std::optional<GunAmmoTables> ResolveGunAmmoTables() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    if (!base) return {};
    GunAmmoTables types{base + 0x33B1500, base + 0x33B1658, base + 0x33C4E80,
                        {base + 0x33CA7E0, base + 0x33CAA90, base + 0x33CBEE8, base + 0x33CC208}};
    if (!IsPrimaryTable(types.weapon, base + 0x44C0230, 0x2C40) ||
        !IsPrimaryTable(types.magazine, base + 0x44BFD10, 0x3F0) ||
        !IsPrimaryTable(types.parameters, base + 0x44C5D00, 0x390)) return {};
    for (const auto table : types.behaviors) {
        if (AmmoPointer(table + kConsumeSlot * sizeof(Address)) != base + kConsumeRva ||
            AmmoPointer(table + kReloadSlot * sizeof(Address)) != base + kReloadRva) return {};
    }
    const std::array<std::uint8_t, 15> consume{0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xD9,
                                              0x8B, 0x89, 0x24, 0x06, 0x00, 0x00};
    const std::array<std::uint8_t, 14> reload{0x44, 0x8B, 0x81, 0x28, 0x06, 0x00, 0x00,
                                             0x4C, 0x8B, 0x91, 0xB0, 0x05, 0x00, 0x00};
    const std::array<std::uint8_t, 12> magazine{0x39, 0x93, 0x90, 0x05, 0x00, 0x00, 0x74, 0x25, 0x48, 0x8B, 0xC7, 0x48};
    if (!AmmoCodeMatches(base + kConsumeRva, consume) || !AmmoCodeMatches(base + kReloadRva, reload) ||
        !AmmoCodeMatches(base + kMagazineLookupRva, magazine)) return {};
    return types;
}

static std::optional<GunAmmo> ReadTwice(std::uintptr_t player, const GunTables& guns, const GunAmmoTables& types, bool any_class) noexcept {
    if (!player) return {};
    const auto gun = PlayersGun(player, guns);
    const auto first = gun ? ReadOnce(*gun, types, any_class) : std::nullopt;
    if (!first || ReadOnce(*gun, types, any_class) != first) return {};
    const auto current = PlayersGun(player, guns);
    if (!current || current->weapon != gun->weapon || current->id != gun->id || current->state != gun->state) return {};
    return first->ammo;
}

std::optional<GunAmmo> ReadGunAmmo(std::uintptr_t player, const GunTables& guns, const GunAmmoTables& types) noexcept {
    return ReadTwice(player, guns, types, false);
}

std::optional<GunAmmo> ReadGunRounds(std::uintptr_t player, const GunTables& guns, const GunAmmoTables& types) noexcept {
    return ReadTwice(player, guns, types, true);
}

std::optional<std::uint32_t> LoadGun(Address player, const GunTables& guns, const GunAmmoTables& types,
                                     std::uint16_t model, Address made, bool reload_trial) noexcept {
    const auto gun = player ? PlayersGun(player, guns) : std::nullopt;
    if (!gun || !made || gun->weapon != made || gun->id != model || AmmoPointer(gun->weapon) != types.weapon) return {};
    const auto behavior = AmmoPointer(gun->weapon + kBehavior), table = behavior ? AmmoPointer(behavior) : 0;
    if (!table || AmmoPointer(behavior + kBehaviorOwner) != gun->weapon || !CountsAsGuns(table, types)) return {};
    const auto mode = AmmoPointer(behavior + kAmmoMode), parameters = mode ? AmmoPointer(mode + kAmmoParameter) : 0;
    std::uint32_t loaded, capacity;
    if (!parameters || AmmoPointer(parameters) != types.parameters || !ReadMemory(behavior + kAmmoCounts, loaded) ||
        !ReadMemory(parameters + kCapacity, capacity) || !capacity || capacity > 1000 || loaded > capacity) return {};
    std::uint32_t stored;
    if (!ReadMemory(behavior + kStoredRounds, stored) || stored > capacity) return {};
    std::optional<AmmoReserve> reserve;
    if (reload_trial) {
        // A newly drawn empty gun can drop its magazine as soon as it reaches "ready". Seed the stored
        // and active counts during the draw if the inventory has already confirmed the exact empty feed.
        reserve = ReadAmmoReserve(behavior);
        if (!reserve || reserve->amount || !WritableCount(reserve->field()) ||
            !WritableCount(behavior + kAmmoCounts + sizeof(std::uint32_t))) return {};
        const auto before = ReadGunAmmo(player, guns, types);
        if (loaded || stored || capacity <= 1 || !before || before->id != model || before->entity != made ||
            (before->state != 1 && before->state != 2) || before->mode != mode || before->parameters != parameters ||
            before->loaded || before->reserve || before->capacity != capacity || !before->consumes_rounds || !before->consumes_reserve ||
            before->magazine_count != 0u || AmmoPointer(made + kBehavior) != behavior || ReadAmmoReserve(behavior) != reserve) return {};
    }
    // The stored count first: the game copies it over the one in use when a weapon comes into the hand.
    if (!WritableCount(behavior + kStoredRounds) || !WritableCount(behavior + kAmmoCounts) ||
        !SetCount(behavior + kStoredRounds, stored, capacity) || !SetCount(behavior + kAmmoCounts, loaded, capacity)) return {};
    if (reserve) {
        // One round for a partial reload, then two for a dry reload and its control shot. Never top up existing stock.
        const auto stock = ReadGunAmmo(player, guns, types);
        if (!stock || (stock->state != 1 && stock->state != 2) || stock->id != model || stock->entity != gun->weapon ||
            stock->mode != mode || stock->parameters != parameters || !stock->consumes_rounds || !stock->consumes_reserve ||
            stock->loaded != capacity || stock->capacity != capacity || stock->reserve || stock->magazine_count != 0u ||
            AmmoPointer(gun->weapon + kBehavior) != behavior || ReadAmmoReserve(behavior) != reserve ||
            !SetCount(reserve->field(), 0, 3)) return {};
        reserve->amount = 3;
        if (ReadAmmoReserve(behavior) != reserve || !SetCount(behavior + kAmmoCounts + sizeof(std::uint32_t), 0, 3)) return {};
        auto expected = *stock;
        expected.reserve = 3;
        if (ReadGunAmmo(player, guns, types) != expected) return {};
    }
    return capacity;
}

}  // namespace decima
