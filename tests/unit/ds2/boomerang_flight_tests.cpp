// Issue 143 through the real src/ds2/boomerang.cpp: what the reply of a sample says while the weapon is away, and that no flag of the game
// keeps the hand waiting for good.
#include <windows.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/flying_weapon.h"
#include "ds2/boomerang.h"

namespace {

constexpr auto kGrip = decima::WeaponGrip::Boomerang;
std::atomic<double> g_on = 0;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "boomerang flight: %s\n", why);
    std::exit(1);
}

// As much of the weapon as is read: its parameters, and its behaviour with the slot that throws.
struct Weapon {
    std::array<std::byte, 0x2600> entity{};
    std::array<std::byte, 0x200> params{};
    std::array<std::byte, 0x800> behavior{};
    std::array<std::uintptr_t, 61> table{};

    template <typename T>
    static void Put(std::byte* at, const T& value) { std::memcpy(at, &value, sizeof value); }
    static std::uintptr_t At(const void* data) { return reinterpret_cast<std::uintptr_t>(data); }
    Weapon() {
        Put(params.data() + 0x39, std::uint8_t{2});
        Put(params.data() + 0x3A, std::uint8_t{22});
        Put(entity.data() + 0x2180, At(params.data()));
        Put(entity.data() + 0x21C0, At(behavior.data()));
        Put(behavior.data(), At(table.data()));
        Put(behavior.data() + 0x50, At(entity.data()));
        table[46] = At(GetModuleHandleW(nullptr)) + 0x2009B40;
    }
    void Flies(bool yes) { Put(behavior.data() + 0x7F4, static_cast<std::uint8_t>(yes)); }
    decima::Gun InState(int state) const { return {At(entity.data()), static_cast<std::uint8_t>(state), 138}; }
};

std::string Said(std::uint64_t now, bool out) {
    core::Json reply;
    ds2::SayBoomerang(reply, now, out);
    return reply.Text();
}

void Start(double on) {
    g_on = on;
    live::Host host{};
    host.value = [](const char*, double) -> const std::atomic<double>* { return &g_on; };
    ds2::StartBoomerang(host);
}

void OnlyWatchedWithoutTheSwitch() {
    Weapon weapon;
    Start(0);
    Check(!ds2::BoomerangByHand(weapon.InState(2), kGrip, 1000), "the game alone throws it");
    weapon.Flies(true);
    Check(!ds2::BoomerangByHand(weapon.InState(2), kGrip, 1100) && Said(1100, false) == "{}", "and no hand waits for it");
    Check(ds2::BoomerangReport(1200).find("\"where\": \"away\", \"flights\": 1") != std::string::npos, "but the report has the flight");
    ds2::StopBoomerang();
}

void ThereAndBack() {
    Weapon weapon;
    Start(1);
    Check(ds2::BoomerangByHand(weapon.InState(2), kGrip, 1000) && Said(1000, true) == "{}", "in the hand it is thrown as a grenade is");
    Check(!ds2::BoomerangByHand(weapon.InState(2), decima::WeaponGrip::Grenade, 1000), "a grenade has its own way");
    weapon.Flies(true);
    Check(ds2::BoomerangByHand(weapon.InState(0), kGrip, 1100), "while it flies the hand is still taken, whatever the state");
    Check(Said(1100, true) == "{\"grenade_away\": true}", "the reply says that it is away");
    Check(Said(1200, false) == "{\"grenade\": 138, \"grenade_away\": true}", "and names it where the game has put it away meanwhile");
    weapon.Flies(false);
    Check(Said(3000, true) == "{\"grenade_back\": true}" && Said(3000 + core::FlyingWeapon::kBackMs, true) == "{}", "its return is said for a moment");
    weapon.Flies(true);
    Check(Said(4000, true) == "{\"grenade_away\": true}" && Said(4000 + core::FlyingWeapon::kMostMs, false) == "{}", "a flag that stands for ever frees the hand");
    ds2::StopBoomerang();
    Check(Said(20'000, false) == "{}", "and nothing is left of it when the mod stops");
}

}  // namespace

int main() {
    OnlyWatchedWithoutTheSwitch();
    ThereAndBack();
}
