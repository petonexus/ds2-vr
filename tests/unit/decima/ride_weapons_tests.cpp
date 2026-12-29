// The guns of the vehicle that he drives, against memory laid out as the game's.
#include "decima/ride_weapons.h"

#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ride weapons: %s\n", why);
    std::exit(1);
}

struct Block {
    std::vector<std::byte> bytes;
    explicit Block(std::size_t size) : bytes(size) {}
    std::uintptr_t at() const { return reinterpret_cast<std::uintptr_t>(bytes.data()); }
    void Set(std::size_t offset, const auto& value) { std::memcpy(bytes.data() + offset, &value, sizeof value); }
};

struct Fixture {
    static constexpr std::uintptr_t kTruck = 0x1000, kBike = 0x2000;
    const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    decima::PeoplesMovers movers{{}, {kTruck, kBike}};
    Block vehicle{0xE00}, driver{0x40}, part{0x180}, weapon{0x2200}, behaviour{0x700};
    decima::DrivenSample local{};
    explicit Fixture(bool bike = false) {
        vehicle.Set(0, bike ? kBike : kTruck), vehicle.Set(0x5C0, driver.at()), vehicle.Set(0xDB0, part.at());
        driver.Set(0, base + 0x325E2A0), driver.Set(0x30, vehicle.at());
        part.Set(0, base + 0x33AE078), part.Set(0xC, 3u), part.Set(0x10, vehicle.at()), part.Set(0x118, weapon.at()), part.Set(0x128, 2u);
        weapon.Set(0x2188, std::uint16_t{119}), weapon.Set(0x21C0, behaviour.at());
        behaviour.Set(0x50, weapon.at()), behaviour.Set(0x2F8, 4u), behaviour.Set(0x624, 80u);
        local = {vehicle.bytes.data(), 1, bike, driver.at()};
    }
    auto Read() const { return decima::ReadRideWeapons(local, movers); }
};

}  // namespace

int main() {
    for (const bool bike : {false, true}) {
        Fixture f(bike);
        auto guns = f.Read();
        Check(guns && !(*guns)[0] && (*guns)[1], "a gun on the right side only");
        const decima::RideWeapon want{.kind = 3, .state = 2, .due = 4, .aimed = false, .model = 119, .loaded = 80};
        Check((*guns)[1] == want, "with its state and its rounds");
        f.part.Set(0x178, std::uint8_t{1});
        Check((*f.Read())[1]->aimed, "told to fire at a point");
        f.behaviour.Set(0x50, std::uintptr_t{0});
        guns = f.Read();
        Check((*guns)[1] && !(*guns)[1]->loaded && !(*guns)[1]->due, "a gun of which only the mount is known");
        f.part.Set(0x10, std::uintptr_t{8});
        Check(f.Read() && !(*f.Read())[1], "a part of another vehicle is no gun of this one");
    }
    Fixture other;
    other.part.Set(0, other.base);
    Check(other.Read() && !(*other.Read())[1], "a part of another type, as a battery");
    Fixture left;
    left.driver.Set(0x30, std::uintptr_t{0});
    Check(!left.Read(), "a driver who has left it");
    Fixture none;
    none.local = {};
    Check(!none.Read(), "no ride");
    std::puts("ride_weapons: ok");
}
