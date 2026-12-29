#include "decima/gun_aim.h"

#include <windows.h>

#include <cmath>

#include "core/gun_feel.h"
#include "core/ideas.h"
#include "decima/hand_state.h"
#include "decima/memory.h"
#include "decima/piece_facts.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

// The player's attack plugin hangs from its controller, two links down. Its state byte and the gun in use are in it.
constexpr std::size_t kController = 0x5658, kAttackParent = 0x73A0, kAttack = 0x108, kState = 0x118, kGun = 0x148;
constexpr std::size_t kHandleToEntity = 0x20, kWeaponId = 0x2188;
constexpr std::size_t kParameters = 0x2180, kCategory = 0x39, kDetail = 0x3A, kBothHands = 0x1EB, kHandGrenade = 0x1D9;
constexpr std::size_t kGuardAllowed = 0x203, kGuardDamage = 0x75, kGuardRates = 0x238;  // of those parameters
constexpr std::size_t kSelfAim = 0x24C5;  // of the weapon
constexpr std::uint16_t kMechanicalDog = 208;  // EDSWeaponId::MechBaggage_Dog
constexpr std::uint16_t kFirstBoomerang = 138, kLastBoomerang = 139;
constexpr std::uint8_t kThrow = 2, kThrowableBaggage = 19, kComesBack = 22, kSprays = 7, kCoatingSpray = 37;  // EDSWeaponCategory, EDSWeaponDetailCategory
// The behaviour of a weapon names the weapon and its aim block. In the block, the first word says which fields are valid,
// and bit 0 means the target point, three doubles.
constexpr std::size_t kBehaviourWeapon = 0x50, kBehaviourAim = 0x390, kPoint = 0x08;
constexpr std::uint32_t kHasPoint = 1, kHasVelocity = 0x80;
constexpr std::size_t kBehaviour = 0x21C0, kCharge = 0x338;  // of a weapon, and the share of its charge in that
constexpr std::size_t kRoundsDue = 0x5BC;  // of a behaviour that fires projectiles: how many leave in this update
// The description of a bullet.
constexpr std::size_t kStart = 0x78, kVelocity = 0x90;

Address Pointer(Address at) noexcept {
    Address value = 0;
    return ReadMemory(at, value) ? value : 0;
}

Address AttackPlugin(std::uintptr_t player, const GunTables& tables) noexcept {
    const auto controller = Pointer(player + kController);
    const auto parent = controller && Pointer(controller) == tables.controller ? Pointer(controller + kAttackParent) : 0;
    const auto plugin = parent ? Pointer(parent + kAttack) : 0;
    return plugin && Pointer(plugin) == tables.attack ? plugin : 0;
}

}  // namespace

std::optional<GunTables> ResolveGunTables() noexcept {
    const auto hands = ResolveHandTables();
    if (!hands) return {};
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    return GunTables{hands->controller, base + 0x325CD48, base + 0xA1DED00, ResolvePieceText()};
}

bool PlayersAttack(const void* plugin, std::uintptr_t player, const GunTables& tables) noexcept {
    return plugin && player && reinterpret_cast<Address>(plugin) == AttackPlugin(player, tables);
}

std::optional<Gun> PlayersGun(std::uintptr_t player, const GunTables& tables) noexcept {
    const auto plugin = AttackPlugin(player, tables);
    const auto handle = plugin ? Pointer(plugin + kGun) : 0;
    Gun gun{handle - kHandleToEntity, 0, 0};
    if (handle < kHandleToEntity || !ReadMemory(plugin + kState, gun.state)) return {};
    ReadMemory(gun.weapon + kWeaponId, gun.id);
    return gun;
}

bool PlayersBullet(const void* behaviour, std::uintptr_t player, const GunTables& tables) noexcept {
    const auto at = reinterpret_cast<Address>(behaviour);
    const auto gun = at ? PlayersGun(player, tables) : std::nullopt;
    return gun && Pointer(at + kBehaviourWeapon) == gun->weapon;
}

WeaponGrip GripOf(const Gun& gun) noexcept {
    const auto parameters = Pointer(gun.weapon + kParameters);
    std::uint8_t category = 0, both = 0, detail = 0;
    if (!parameters || !ReadMemory(parameters + kCategory, category)) return WeaponGrip::Other;
    if (gun.id == kMechanicalDog && category == kThrow) {
        return ReadMemory(parameters + kDetail, detail) && detail == kThrowableBaggage
                   ? WeaponGrip::MechanicalDog : WeaponGrip::Other;
    }
    // It has no grenade's flag, and what it is does not hang on that. Only its number and its own detail together name it.
    if ((gun.id == kFirstBoomerang || gun.id == kLastBoomerang) && category == kThrow && core::Ideas::On(core::Idea::Boomerang)) {
        return ReadMemory(parameters + kDetail, detail) && detail == kComesBack ? WeaponGrip::Boomerang : WeaponGrip::Other;
    }
    std::uint8_t grenade = 0;
    if (ReadMemory(parameters + kHandGrenade, grenade) && grenade == 1) {
        // The flag is not the class. The throw list also holds baggage and other throwables, and the detail names the hand
        // grenades: 17 and 18. Anything else with the flag is left to the game's own controls.
        return category == kThrow && ReadMemory(parameters + kDetail, detail) && (detail == 17 || detail == 18)
                   ? WeaponGrip::Grenade : WeaponGrip::Other;
    }
    if (category == 5) return WeaponGrip::Cord;
    if (category != 1 || !ReadMemory(parameters + kBothHands, both) || both > 1 ||
        !ReadMemory(parameters + kDetail, detail)) return WeaponGrip::Other;
    // IsUseBothHands denotes a requirement. A carried rifle or shotgun can still have a fore-end without it.
    // 9 to 15 are the bola, sticky, maser and rail guns and the launchers: heavy, two-handed, no flag needed. 16 is a turret.
    if (both || (detail >= 1 && detail <= 6) || (detail >= 9 && detail <= 15)) return WeaponGrip::LongGun;
    return detail == 7 || detail == 8 ? WeaponGrip::Pistol : WeaponGrip::Other;
}

std::optional<bool> SprayOnSelf(const Gun& gun) noexcept {
    const auto parameters = Pointer(gun.weapon + kParameters);
    std::uint8_t category = 0, detail = 0, self = 0;
    if (!parameters || !ReadMemory(parameters + kCategory, category) || category != kSprays ||
        !ReadMemory(parameters + kDetail, detail) || detail != kCoatingSpray || !ReadMemory(gun.weapon + kSelfAim, self) || self > 1) return {};
    return self == 1;
}

std::optional<FirearmDetail> ReadFirearmDetail(const Gun& gun) noexcept {
    const auto parameters = Pointer(gun.weapon + kParameters);
    std::uint8_t category = 0, detail = 0;
    if (!parameters || !ReadMemory(parameters + kCategory, category) || category != 1 ||
        !ReadMemory(parameters + kDetail, detail)) return {};
    return static_cast<FirearmDetail>(detail);
}

std::optional<WeaponGuard> ReadWeaponGuard(const Gun& gun) noexcept {
    const auto parameters = Pointer(gun.weapon + kParameters);
    WeaponGuard guard;
    if (!parameters || !ReadMemory(parameters + kGuardAllowed, guard.allowed) ||
        !ReadMemory(parameters + kGuardDamage, guard.takes_damage) || !ReadMemory(parameters + kGuardRates, guard.rates)) return {};
    return guard;
}

std::optional<float> ReadGunCharge(const Gun& gun) noexcept {
    const auto behaviour = core::GunCharging(gun.state) ? Pointer(gun.weapon + kBehaviour) : 0;
    float share = 0;
    if (!behaviour || Pointer(behaviour + kBehaviourWeapon) != gun.weapon || !ReadMemory(behaviour + kCharge, share) ||
        !(share >= 0 && share <= 1)) return {};
    return share;
}

bool LaunchDue(const void* behaviour) noexcept {
    std::int32_t rounds = 0;
    return behaviour && ReadMemory(reinterpret_cast<Address>(behaviour) + kRoundsDue, rounds) && rounds != 0;
}

std::optional<Reticle> TakeReticle(const void* behaviour, std::uintptr_t player, const GunTables& tables, Projectile kind) noexcept {
    const auto at = reinterpret_cast<Address>(behaviour);
    const auto gun = at ? PlayersGun(player, tables) : std::nullopt;
    if (!gun || Pointer(at + kBehaviourWeapon) != gun->weapon) return {};
    Reticle taken{Pointer(at + kBehaviourAim), 0, {}, *gun};
    if (!ReadMemory(taken.block, taken.word)) return {};
    if (taken.word & kHasPoint) {
        std::array<double, 3> point;
        if (ReadMemory(taken.block + kPoint, point)) taken.point = point;
    }
    taken.taken = taken.word & (kind == Projectile::Launched ? kHasPoint | kHasVelocity : kHasPoint);
    if (taken.taken) InterlockedAnd(reinterpret_cast<volatile long*>(taken.block), static_cast<long>(~taken.taken));  // the other bits as they are
    return taken;
}

void GiveBackReticle(const Reticle& taken) noexcept {
    if (taken.taken) InterlockedOr(reinterpret_cast<volatile long*>(taken.block), static_cast<long>(taken.taken));
}

std::optional<Bullet> ReadBullet(const void* description) noexcept {
    const auto at = reinterpret_cast<Address>(description);
    Bullet bullet{};
    if (!at || !ReadMemory(at + kStart, bullet.start) || !ReadMemory(at + kVelocity, bullet.velocity)) return {};
    for (const double value : bullet.start) {
        if (!std::isfinite(value)) return {};
    }
    for (const float value : bullet.velocity) {
        if (!std::isfinite(value)) return {};
    }
    return bullet;
}

}  // namespace decima
