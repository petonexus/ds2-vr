// Issue 143: the boomerang takes the grenade's way out of the hand, and its behaviour says whether it is in the air.
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "decima/grenade_spawn.h"

namespace {
using namespace decima;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "boomerang: %s\n", why);
    std::exit(1);
}
void Put(auto& bytes, std::size_t offset, const auto& value) { std::memcpy(bytes.data() + offset, &value, sizeof value); }
std::uintptr_t At(const auto& bytes) { return reinterpret_cast<std::uintptr_t>(bytes.data()); }

struct Fixture {
    std::array<std::byte, 0x2600> weapon{};
    std::array<std::byte, 0x200> params{};
    std::array<std::byte, 0x800> behavior{};
    std::array<std::uintptr_t, 61> table{};
    Gun gun{At(weapon), 2, 138};

    Fixture() {
        Put(params, 0x39, std::uint8_t{2});
        Put(params, 0x3A, std::uint8_t{22});
        Put(weapon, 0x2180, At(params));
        Put(weapon, 0x21C0, At(behavior));
        Put(behavior, 0, At(table));
        Put(behavior, 0x50, At(weapon));
        table[46] = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x2009B40;
    }
    void Says(int flying, int back) { Put(behavior, 0x7F4, std::array{static_cast<std::uint8_t>(flying), static_cast<std::uint8_t>(back)}); }
};

void Flight() {
    Fixture f;
    Check(ReadBoomerangFlight(f.gun) == BoomerangFlight{false, false}, "in the hand it does not fly");
    f.Says(1, 0);
    Check(ReadBoomerangFlight(f.gun) == BoomerangFlight{true, false}, "the first byte stands for the flight");
    f.Says(0, 1);
    Check(ReadBoomerangFlight(f.gun) == BoomerangFlight{false, true}, "the second for the update of the return");
    f.Says(7, 0);
    Check(!ReadBoomerangFlight(f.gun), "bytes that are no answer are none");
    f.Says(1, 0);
    Check(!ReadBoomerangFlight({f.gun.weapon, 2, 78}), "another number is no boomerang");
    Put(f.behavior, 0x50, At(f.params));
    Check(!ReadBoomerangFlight(f.gun), "nor the behaviour of another weapon");
    Put(f.behavior, 0x50, At(f.weapon));
    f.table[46] = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x201F260;
    Check(!ReadBoomerangFlight(f.gun), "a grenade's behaviour has other things at that place");
}

void Leaves() {
    Fixture f;
    Put(f.behavior, 0x5BC, std::uint32_t{1});
    Check(GrenadeOwnsBehavior(f.behavior.data(), f.gun) && ReadGrenadeThrowRequest(f.behavior.data(), f.gun) == std::uint32_t{1},
          "its throw is asked for as a grenade's is");
    Check(TakeGrenadeVelocity(f.behavior.data(), f.gun, {4, 5, 6}).has_value(), "and takes the velocity of the hand");
    std::array<float, 3> velocity{};
    std::memcpy(&velocity, f.weapon.data() + 0x25F0, sizeof velocity);
    Check(velocity == std::array{4.f, 5.f, 6.f}, "in the field that it reads");
    Check(!ReadGrenadeStock(f.gun) && !GrenadesGone(f.gun), "it has no stock that could run out");
    std::array<std::byte, 0x80> block{};
    constexpr std::uintptr_t player = 0x12340;
    Put(block, 0x20, player);
    Put(block, 0x28, At(f.weapon));
    Put(block, 0x70, std::array{1.f, 3.f, .5f});
    const auto launch = ReadGrenadeLaunch(block.data(), player, f.gun);
    Check(launch && launch->model == 138 && launch->velocity[1] == 3, "its launch is the same block");
    Check(ThrownByHand(WeaponGrip::Boomerang) && ThrownByHand(WeaponGrip::Grenade) && !ThrownByHand(WeaponGrip::MechanicalDog) &&
          !ThrownByHand(WeaponGrip::Other), "nothing else leaves the hand so");
}

}  // namespace

int main() {
    Flight();
    Leaves();
}
