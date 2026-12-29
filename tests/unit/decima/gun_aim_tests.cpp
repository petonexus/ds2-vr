#include "decima/gun_aim.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {
using namespace decima;
using Block = std::vector<std::byte>;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "gun aim: %s\n", why);
    std::exit(1);
}

void Put(Block& block, std::size_t offset, const auto& value) {
    Check(offset + sizeof value <= block.size(), "the fixture owns the field");
    std::memcpy(block.data() + offset, &value, sizeof value);
}

template <typename T>
T Get(const Block& block, std::size_t offset) {
    T value{};
    std::memcpy(&value, block.data() + offset, sizeof value);
    return value;
}

std::uintptr_t At(const Block& block) { return reinterpret_cast<std::uintptr_t>(block.data()); }

struct Fixture {
    static constexpr GunTables kTables{0x100, 0x200};
    static constexpr std::size_t kAim = 0x2500;
    static constexpr std::uint32_t kPoint = 1, kPath = 0x20, kSecond = 8, kLaunch = 0x80;
    Block player = Block(0x5700), controller = Block(0x73B0), parent = Block(0x110), plugin = Block(0x150);
    Block gun = Block(0x2600), other = Block(0x2600), behaviour = Block(0x3A0), others = Block(0x3A0), bullet = Block(0xB0);

    Fixture() {
        Put(player, 0x5658, At(controller));
        Put(controller, 0, kTables.controller);
        Put(controller, 0x73A0, At(parent));
        Put(parent, 0x108, At(plugin));
        Put(plugin, 0, kTables.attack);
        Put(plugin, 0x118, std::uint8_t{4});  // aiming
        Put(plugin, 0x148, At(gun) + 0x20);
        Put(gun, 0x2188, std::uint16_t{7});
        for (auto* weapon : {&gun, &other}) {
            Put(*weapon, kAim, std::uint32_t{kPoint | kSecond | kPath});
            Put(*weapon, kAim + 8, std::array{10.0, 20.0, 30.0});  // where the camera's reticle points
        }
        Put(behaviour, 0x50, At(gun));
        Put(behaviour, 0x390, At(gun) + kAim);
        Put(others, 0x50, At(other));
        Put(others, 0x390, At(other) + kAim);
        Put(bullet, 0x78, std::array{1.0, 2.0, 3.0});
        Put(bullet, 0x90, std::array{0.0f, 600.0f, 0.0f, 0.0f});
    }
    std::uintptr_t Player() const { return At(player); }
    std::uint32_t Word(const Block& weapon) const { return Get<std::uint32_t>(weapon, kAim); }
};

}  // namespace

int main() {
    {
        Fixture f;
        const auto gun = *PlayersGun(f.Player(), Fixture::kTables);
        Check(GripOf(gun) == WeaponGrip::Other, "a missing parameter has no support grip");
        Block parameters(0x200);
        Put(f.gun, 0x2180, At(parameters));
        Put(parameters, 0x39, std::uint8_t{1});
        Put(parameters, 0x3A, std::uint8_t{7});
        Check(GripOf(gun) == WeaponGrip::Pistol, "one-handed firearm");
        for (int detail = 1; detail <= 6; ++detail) {
            Put(parameters, 0x3A, static_cast<std::uint8_t>(detail));
            Check(GripOf(gun) == WeaponGrip::LongGun, "rifles and shotguns support the fore-end even when usable one-handed");
        }
        // The giant weapon and the launcher are classes 9 to 15 and need no flag: both hands, the left one on the fore-end.
        for (int detail = 9; detail <= 15; ++detail) {
            Put(parameters, 0x3A, static_cast<std::uint8_t>(detail));
            Check(GripOf(gun) == WeaponGrip::LongGun, "heavy firearms take the left hand on the fore-end too");
        }
        Put(parameters, 0x3A, std::uint8_t{16});
        Check(GripOf(gun) == WeaponGrip::Other, "an undeployed turret is not carried in two hands");
        Put(parameters, 0x3A, std::uint8_t{0});
        Check(GripOf(gun) == WeaponGrip::Other, "an unknown class without the two-hand flag keeps the refusal");
        Put(parameters, 0x3A, std::uint8_t{10});
        Put(parameters, 0x1EB, std::uint8_t{1});
        Check(GripOf(gun) == WeaponGrip::LongGun, "fore-end support for a long gun");
        Put(parameters, 0x39, std::uint8_t{5});
        Check(GripOf(gun) == WeaponGrip::Cord, "a cord keeps two independent ends");
        Put(parameters, 0x39, std::uint8_t{4});
        Check(GripOf(gun) == WeaponGrip::Other, "a construction tool cannot pull the support hand to the barrel");
        Check(!SprayOnSelf(gun), "and is no spray");
        Put(parameters, 0x39, std::uint8_t{7});
        Put(parameters, 0x3A, std::uint8_t{36});
        Check(!SprayOnSelf(gun), "nor is what else sprays");
        Put(parameters, 0x3A, std::uint8_t{37});
        Check(SprayOnSelf(gun) == false && GripOf(gun) == WeaponGrip::Other, "the coating spray goes ahead");
        Put(f.gun, 0x24C5, std::uint8_t{1});
        Check(SprayOnSelf(gun) == true, "or on himself");
        Put(f.gun, 0x24C5, std::uint8_t{9});
        Check(!SprayOnSelf(gun), "and a value that is neither says nothing");
        Put(parameters, 0x3A, std::uint8_t{0});
        Put(parameters, 0x39, std::uint8_t{1});
        Put(parameters, 0x1EB, std::uint8_t{2});
        Check(GripOf(gun) == WeaponGrip::Other, "a corrupt two-hand flag has no support grip");
    }
    {
        // The throw list holds more than grenades. The flag at +0x1D9 alone must not make an item a grenade.
        Fixture f;
        const auto gun = *PlayersGun(f.Player(), Fixture::kTables);
        Block parameters(0x200);
        Put(f.gun, 0x2180, At(parameters));
        Put(parameters, 0x39, std::uint8_t{2});
        Put(parameters, 0x1D9, std::uint8_t{1});
        for (const int detail : {17, 18}) {
            Put(parameters, 0x3A, static_cast<std::uint8_t>(detail));
            Check(GripOf(gun) == WeaponGrip::Grenade, "a hand grenade is a throwable with its flag and its own detail");
        }
        for (const int detail : {19, 20, 21, 22, 0}) {
            Put(parameters, 0x3A, static_cast<std::uint8_t>(detail));
            Check(GripOf(gun) == WeaponGrip::Other, "another throwable or a placeable is no grenade, flag or not");
        }
        for (const std::uint16_t model : std::array<std::uint16_t, 4>{137, 138, 139, 140}) {
            Put(f.gun, 0x2188, model);
            Put(parameters, 0x3A, std::uint8_t{22});
            const auto thrown = *PlayersGun(f.Player(), Fixture::kTables);
            const bool returns = model == 138 || model == 139;
            Check(GripOf(thrown) == (returns ? WeaponGrip::Boomerang : WeaponGrip::Other), "the two boomerangs, and no neighbour of theirs");
            Put(parameters, 0x3A, std::uint8_t{18});
            Check(GripOf(thrown) == (returns ? WeaponGrip::Other : WeaponGrip::Grenade), "the detail has to agree with the number");
        }
        Put(f.gun, 0x2188, std::uint16_t{7});
        Put(parameters, 0x3A, std::uint8_t{18});
        Put(parameters, 0x39, std::uint8_t{1});
        Check(GripOf(gun) == WeaponGrip::Other, "the flag on a firearm is not a grenade");
        Put(parameters, 0x39, std::uint8_t{2});
        Put(parameters, 0x1D9, std::uint8_t{0});
        Check(GripOf(gun) == WeaponGrip::Other, "no flag, no grenade");
    }
    {
        // Issue 144 hangs on one byte of the cord's parameters. A wrong neighbour would answer it wrongly.
        Fixture f;
        const auto gun = *PlayersGun(f.Player(), Fixture::kTables);
        Check(!ReadWeaponGuard(gun), "a weapon without parameters says nothing of a guard");
        Block parameters(0x248);
        Put(f.gun, 0x2180, At(parameters));
        Put(parameters, 0x202, std::uint8_t{9});
        Put(parameters, 0x203, std::uint8_t{1});
        Put(parameters, 0x204, std::uint8_t{9});
        Put(parameters, 0x75, std::uint8_t{2});
        Put(parameters, 0x238, std::array{0.25f, 0.5f, 0.75f, 1.0f});
        const auto guard = ReadWeaponGuard(gun);
        Check(guard && guard->allowed == 1 && guard->takes_damage == 2, "the two bytes of a guard, each from its own place");
        Check(guard->rates == std::array{0.25f, 0.5f, 0.75f, 1.0f}, "and the four rates in their order");
    }
    {
        Fixture f;
        Check(PlayersBullet(f.behaviour.data(), f.Player(), Fixture::kTables), "a bullet of the player's gun is the player's");
        Check(!PlayersBullet(f.others.data(), f.Player(), Fixture::kTables), "one of another weapon is not");
        Check(!PlayersBullet(nullptr, f.Player(), Fixture::kTables), "nor is no behaviour");
        Put(f.plugin, 0x148, std::uintptr_t{0});
        Check(!PlayersBullet(f.behaviour.data(), f.Player(), Fixture::kTables), "nor any bullet while no gun is selected");
    }
    {
        Fixture f;
        const auto gun = PlayersGun(f.Player(), Fixture::kTables);
        Check(gun && gun->weapon == At(f.gun) && gun->state == 4 && gun->id == 7, "the gun in use, its state and its id");
        Check(PlayersAttack(f.plugin.data(), f.Player(), Fixture::kTables) &&
              !PlayersAttack(f.plugin.data(), f.Player() + 8, Fixture::kTables) &&
              !PlayersAttack(f.other.data(), f.Player(), Fixture::kTables),
              "a firing acknowledgement must belong to the exact current local attack plugin");
        Put(f.plugin, 0x118, std::uint8_t{0});
        Check(PlayersGun(f.Player(), Fixture::kTables)->state == 0, "a selected gun that is not drawn is still the gun");
        Put(f.plugin, 0x148, std::uintptr_t{0});
        Check(!PlayersGun(f.Player(), Fixture::kTables), "no gun selected");
        Put(f.plugin, 0x148, At(f.gun) + 0x20);
        Put(f.plugin, 0, std::uintptr_t{0x999});
        Check(!PlayersGun(f.Player(), Fixture::kTables) && !PlayersAttack(f.plugin.data(), f.Player(), Fixture::kTables),
              "another plugin type can supply neither a gun nor a firing acknowledgement");
        Put(f.plugin, 0, Fixture::kTables.attack);
        Put(f.controller, 0, std::uintptr_t{0x999});
        Check(!PlayersGun(f.Player(), Fixture::kTables), "another controller is no player");
        Check(!PlayersGun(0, Fixture::kTables), "nobody is no player");
        Check(!ResolveGunTables(), "only the game has these types");
    }
    {
        Fixture f;
        const auto taken = TakeReticle(f.behaviour.data(), f.Player(), Fixture::kTables);
        Check(taken && taken->block == At(f.gun) + Fixture::kAim && taken->point == std::array{10.0, 20.0, 30.0},
              "the player's gun gives up the point that the reticle chose, and says where it was");
        Check(taken->owner.weapon == At(f.gun) && taken->owner.id == 7, "the shot retains the identity of that very weapon");
        Check(f.Word(f.gun) == (Fixture::kSecond | Fixture::kPath), "and only that bit is gone from its block");
        Check(Get<std::array<double, 3>>(f.gun, Fixture::kAim + 8) == std::array{10.0, 20.0, 30.0}, "the point itself is not touched");
        GiveBackReticle(*taken);
        Check(f.Word(f.gun) == (Fixture::kPoint | Fixture::kSecond | Fixture::kPath), "the game finds its block as it left it");
    }
    {
        // The grenade launcher reads two things from the block: the camera's target, and a ready-made launch velocity that wins
        // over it. With either left in, the grenade goes where the head looks and the barrel in the hand means nothing.
        for (const std::uint32_t chosen : {Fixture::kPoint, Fixture::kLaunch, Fixture::kPoint | Fixture::kLaunch, std::uint32_t{0}}) {
            Fixture f;
            Put(f.gun, Fixture::kAim, chosen | Fixture::kSecond | Fixture::kPath);
            const auto taken = TakeReticle(f.behaviour.data(), f.Player(), Fixture::kTables, Projectile::Launched);
            Check(taken && f.Word(f.gun) == (Fixture::kSecond | Fixture::kPath), "a launched grenade follows the barrel, not the camera");
            Check(taken->point.has_value() == ((chosen & Fixture::kPoint) != 0), "and only a chosen point is reported");
            GiveBackReticle(*taken);
            Check(f.Word(f.gun) == (chosen | Fixture::kSecond | Fixture::kPath), "and the game finds exactly the bits it left");
        }
        Fixture f;
        Put(f.gun, Fixture::kAim, Fixture::kPoint | Fixture::kLaunch);
        const auto bullet = TakeReticle(f.behaviour.data(), f.Player(), Fixture::kTables);
        Check(bullet && f.Word(f.gun) == Fixture::kLaunch, "a bullet never touches the launch velocity it does not read");
        GiveBackReticle(*bullet);
        Check(f.Word(f.gun) == (Fixture::kPoint | Fixture::kLaunch), "nor gives back one it did not take");
        Check(!TakeReticle(f.others.data(), f.Player(), Fixture::kTables, Projectile::Launched) &&
              f.Word(f.other) == (Fixture::kPoint | Fixture::kSecond | Fixture::kPath), "someone else's launcher keeps its target");
    }
    {
        // The launcher's function runs on frames that fire nothing too. Those are neither steered nor counted.
        Fixture f;
        f.behaviour.resize(0x5C0);
        Check(!LaunchDue(f.behaviour.data()), "no round due, no launch");
        Put(f.behaviour, 0x5BC, std::int32_t{1});
        Check(LaunchDue(f.behaviour.data()), "one round due");
        Check(!LaunchDue(nullptr), "no weapon, no launch");
    }
    {
        Fixture f;
        Put(f.gun, 0x21C0, At(f.behaviour));
        Put(f.behaviour, 0x338, .5f);
        auto gun = *PlayersGun(f.Player(), Fixture::kTables);
        Check(!ReadGunCharge(gun), "a gun that is only aimed gathers nothing");
        gun.state = 5;
        Check(ReadGunCharge(gun) == .5f, "half full");
        Put(f.behaviour, 0x338, 1.5f);
        Check(!ReadGunCharge(gun), "more than full is something else");
        Put(f.behaviour, 0x338, 1.f);
        Check(ReadGunCharge(gun) == 1.f, "full");
        Put(f.behaviour, 0x50, At(f.other));
        Check(!ReadGunCharge(gun), "a behaviour that belongs to another weapon says nothing");
    }
    {
        Fixture f;
        Check(!TakeReticle(f.others.data(), f.Player(), Fixture::kTables), "another weapon's bullet is left to the reticle");
        Check(f.Word(f.other) == (Fixture::kPoint | Fixture::kSecond | Fixture::kPath), "and its block is not touched");
        Check(!TakeReticle(nullptr, f.Player(), Fixture::kTables), "no weapon is no player's");
        Check(!TakeReticle(f.behaviour.data(), f.Player() + 8, Fixture::kTables), "nor is a gun when the player is not found");
        Put(f.plugin, 0x148, std::uintptr_t{0});
        Check(!TakeReticle(f.behaviour.data(), f.Player(), Fixture::kTables) && f.Word(f.gun) & Fixture::kPoint,
              "with no gun selected every weapon is someone else's");
    }
    {
        Fixture f;
        Put(f.gun, Fixture::kAim, std::uint32_t{Fixture::kSecond});
        const auto taken = TakeReticle(f.behaviour.data(), f.Player(), Fixture::kTables);
        Check(taken && !taken->point, "a bullet the reticle gave no point has none to take");
        GiveBackReticle(*taken);
        Check(f.Word(f.gun) == Fixture::kSecond, "and nothing comes back that was never there");
    }
    {
        Fixture f;
        const auto bullet = ReadBullet(f.bullet.data());
        Check(bullet && bullet->start == std::array{1.0, 2.0, 3.0} && bullet->velocity == std::array{0.0f, 600.0f, 0.0f},
              "where the bullet begins and its direction times its speed");
        Put(f.bullet, 0x90, std::array{0.0f, std::nanf(""), 0.0f, 0.0f});
        Check(!ReadBullet(f.bullet.data()) && !ReadBullet(nullptr), "a description that is not one says nothing");
    }
    return 0;
}
