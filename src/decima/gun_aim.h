// Where a bullet of the player's gun goes. The game aims it at one point that the reticle picks from the camera; without
// that point it leaves along the barrel. Only in the build whose types these are.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

// Fills the description of one bullet, once for each shot and on the weapon's own thread. RCX is the weapon's behaviour,
// RDX the description. The answer is passed on as the game gave it, whatever it is.
using BulletDescription = std::uint64_t(void* behaviour, void* description);
inline constexpr Signature kBulletDescription{
    "Bullet description, virtual slot 84",
    "48 8B C4 48 89 58 18 55 56 57 41 54 41 55 41 56 41 57 48 81 EC A0 00 00 00 C5 F8 29 70 B8"};

// The grenade launcher has no bullet description. Its behaviour forms the projectile itself here, from the same aim block.
// RCX is the behaviour, and the second argument passes through. It fires only while LaunchDue.
using LauncherShot = std::uint64_t(void* behaviour, void* update);
inline constexpr Signature kLauncherShot{
    "Grenade launcher shot, virtual slot 46",
    "4C 8B DC 53 48 81 EC 70 01 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 84 24 50 01 00 00"};
bool LaunchDue(const void* behaviour) noexcept;
// Rockets and missiles have a description of their own, with the arguments of the bullet's. It reads both the point and the
// velocity of the aim block, and without them sends the round along the tube. Locked targets lie elsewhere and stay.
inline constexpr Signature kMissileDescription{
    "Missile description, virtual slot 85",
    "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 4C 89 74 24 20 41 57 48 83 EC 50 48 8B F9 48 8B DA 48 8B 49 50"};
// The bola gun turns its round towards the point of the aim block by itself, and without one leaves it along the barrel.
inline constexpr Signature kBolaShot{
    "Bola gun shot, virtual slot 46",
    "40 53 48 81 EC 70 01 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 84 24 10 01 00 00 83 B9 BC 05 00 00 00"};

struct GunTables {
    std::uintptr_t controller, attack;  // the tables of the player's controller and of its attack plugin
    std::uintptr_t selector = 0;  // address of the global naming the game's own selector
    std::uintptr_t text = 0;      // the table of the game's texts. Without it the wheel uses the panel's own words
};
std::optional<GunTables> ResolveGunTables() noexcept;

// The gun the player has in use, as its attack plugin holds it.
struct Gun {
    std::uintptr_t weapon;  // the weapon's entity
    std::uint8_t state;     // 0 not drawn, 1 drawing, 2 ready, 3 firing from ready, 4 aiming, 5 charging, 6 firing while aiming, 8 reloading
    std::uint16_t id;
};
// Nothing unless each part on the way from the player is what it should be, and a gun is selected.
std::optional<Gun> PlayersGun(std::uintptr_t player, const GunTables& tables) noexcept;
bool PlayersAttack(const void* plugin, std::uintptr_t player, const GunTables& tables) noexcept;
enum class WeaponGrip { Other, Pistol, LongGun, Cord, Grenade, MechanicalDog, Boomerang };
WeaponGrip GripOf(const Gun& gun) noexcept;
std::optional<bool> SprayOnSelf(const Gun& gun) noexcept;  // the coating spray: on the player himself, or ahead. Nothing for anything else
// How full the charge is of a gun that gathers one, 0 to 1. Nothing in any other state.
std::optional<float> ReadGunCharge(const Gun& gun) noexcept;
enum class FirearmDetail : std::uint8_t {
    HeavyMachineGun = 5, Handgun = 7, BloodHandgun = 8, GrenadeLauncher = 13, RocketLauncher = 14, MissileLauncher = 15,
    UndeployedTurret = 16, DeployedTurret = 38
};
std::optional<FirearmDetail> ReadFirearmDetail(const Gun& gun) noexcept;
// What the game asks of a weapon in the hands before it may guard with it, as it lies in the weapon's parameters. Read only.
struct WeaponGuard {
    std::uint8_t allowed = 0;       // whether it can guard at all
    std::uint8_t takes_damage = 0;  // whether a blow still hurts then
    std::array<float, 4> rates{};
};
std::optional<WeaponGuard> ReadWeaponGuard(const Gun& gun) noexcept;
// Whether a bullet's behaviour is that of the player's gun in use.
bool PlayersBullet(const void* behaviour, std::uintptr_t player, const GunTables& tables) noexcept;

// What the reticle chose for a bullet: the block the game keeps it in, the first word of that block, and the target point
// when its bit was set.
struct Reticle {
    std::uintptr_t block;
    std::uint32_t word;
    std::optional<std::array<double, 3>> point;
    Gun owner{};  // selected instance at the instant the bullet belongs to this gun
    std::uint32_t taken = 0;  // the bits taken out, which go back
};
enum class Projectile { Bullet, Launched };
// A bullet of the player's own gun, and no other, is let to follow the barrel: the point is taken out of its block. That
// is the whole change. A launched grenade also obeys a velocity kept in the block, so that is taken out for it too.
// Nothing for the bullet of any other weapon, and nothing is touched then.
std::optional<Reticle> TakeReticle(const void* behaviour, std::uintptr_t player, const GunTables& tables,
                                   Projectile kind = Projectile::Bullet) noexcept;
// Right after the description is filled, so that whatever else reads the block this frame finds what the game left.
void GiveBackReticle(const Reticle& taken) noexcept;

struct Bullet {
    std::array<double, 3> start;      // in the world
    std::array<float, 3> velocity;    // direction times speed, in the world
};
std::optional<Bullet> ReadBullet(const void* description) noexcept;

}  // namespace decima
