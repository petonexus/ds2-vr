// Issue 143: the hand waits for a weapon in the air, and never for one that does not come.
#include "core/flying_weapon.h"

#include <cstdio>
#include <cstdlib>

namespace {
using core::FlyingWeapon;
using Where = FlyingWeapon::Where;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "flying weapon: %s\n", why);
    std::exit(1);
}

void ComesBack() {
    FlyingWeapon weapon;
    Check(weapon.Follow(1000, false) == Where::Hand, "in the hand it is not away");
    Check(weapon.Follow(1016, true) == Where::Away && weapon.Follow(3000, true) == Where::Away, "it is away for the whole flight");
    Check(weapon.Follow(3500, false) == Where::Back, "its return is one moment");
    Check(weapon.Follow(3600, false) == Where::Back, "which a look that was lost does not swallow");
    Check(weapon.Follow(3500 + FlyingWeapon::kBackMs, false) == Where::Hand, "and then it is an ordinary weapon again");
    Check(weapon.flights() == 1 && weapon.returns() == 1 && weapon.last_ms() == 3500 - 1016, "the flight is counted and timed once");
    Check(weapon.Follow(3510, true) == Where::Away && weapon.Follow(3520, true) == Where::Away, "a new throw ends the moment of the return");
}

void NeverBlocks() {
    FlyingWeapon weapon;
    weapon.Follow(1000, true);
    Check(weapon.Follow(1500, {}) == Where::Hand, "a reading that fails frees the hand");
    Check(weapon.returns() == 0 && weapon.Follow(1510, false) == Where::Hand, "and is no return");
    weapon.Follow(2000, true);
    Check(weapon.Follow(2000 + FlyingWeapon::kMostMs - 1, true) == Where::Away, "a long flight is still one");
    Check(weapon.Follow(2000 + FlyingWeapon::kMostMs, true) == Where::Hand && weapon.given_up(), "but not a flag that stands for ever");
    Check(weapon.Follow(60'000, true) == Where::Hand, "for as long as it stands");
    Check(weapon.Follow(60'010, false) == Where::Hand && weapon.returns() == 0, "its fall brings nothing back");
    Check(weapon.Follow(60'020, true) == Where::Away, "and the next throw counts again");
}

}  // namespace

int main() {
    ComesBack();
    NeverBlocks();
}
