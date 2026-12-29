// The hit that the guard of a weapon works on (issue 144), as the game lays it out.
#include "decima/weapon_guard.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "weapon hit: %s\n", why);
    std::exit(1);
}

struct Hit {
    std::array<std::byte, 0xA0> bytes{};
    void Put(std::size_t offset, const auto& value) { std::memcpy(bytes.data() + offset, &value, sizeof value); }
    decima::WeaponHit Read() const {
        const auto hit = decima::ReadWeaponHit(bytes.data());
        Check(hit.has_value(), "a whole hit can be read");
        return *hit;
    }
};

}  // namespace

int main() {
    Hit hit;
    hit.Put(0, std::uint16_t{475});
    hit.Put(0x20, std::array{0.f, 1.f, 0.f, 0.f});
    hit.Put(0x90, std::array{30.f, 20.f, 10.f});
    const auto before = hit.Read();
    Check(before.blow.kind == 475 && before.blow.channels[1] == 1 && before.strength == std::array{30.f, 20.f, 10.f}, "kind, push and strengths");
    Check(!decima::WeaponCounted(before, hit.Read()), "a hit that stays as it was met no guard");

    auto pushed = hit, weakened = hit, other = hit;
    pushed.Put(0x20, std::array{0.f, .5f, 0.f, 0.f});
    Check(decima::WeaponCounted(before, pushed.Read()), "a smaller push is a guard");
    weakened.Put(0x98, 0.f);
    Check(decima::WeaponCounted(before, weakened.Read()), "and so is one strength less with the same push");
    other.Put(0, std::uint16_t{480}), other.Put(0x90, 0.f);
    Check(!decima::WeaponCounted(before, other.Read()), "two hits of different kinds say nothing");

    hit.Put(0x94, std::numeric_limits<float>::infinity());
    Check(!decima::ReadWeaponHit(hit.bytes.data()) && !decima::ReadWeaponHit(nullptr), "a hit that makes no sense is none");
}
