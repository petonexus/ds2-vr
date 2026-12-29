// The player's own battery and the colour of its lights, against memory laid out as the game's. No game and no headset.
#include "decima/suit_battery.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace {

using Light = core::SuitBattery::Light;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "suit battery: %s\n", why);
    std::exit(1);
}

struct Fixture {
    static constexpr decima::SuitBatteryTables kTables{0x1000, 0x2000};
    std::vector<std::byte> player = std::vector<std::byte>(0x5800), inventory = std::vector<std::byte>(0x16D00);

    Fixture() {
        Set(player, 0x56D0, inventory.data());
        Inventory(0, kTables.inventory);
        Inventory(0x58, player.data());
        Inventory(0x16C58, kTables.battery);
        Level(1000, 1000);
    }
    static void Set(std::vector<std::byte>& memory, std::size_t at, const auto& value) {
        std::memcpy(memory.data() + at, &value, sizeof value);
    }
    void Inventory(std::size_t at, const auto& value) { Set(inventory, at, value); }
    void Level(float level, float maximum) {
        Inventory(0x16C60, level);
        Inventory(0x16C64, maximum);
    }
    std::optional<decima::SuitCharge> Read() const {
        return decima::ReadSuitCharge(reinterpret_cast<std::uintptr_t>(player.data()), kTables);
    }
    void Shows(unsigned percent, Light light, const char* why) const {
        const auto charge = Read();
        Check(charge && charge->Gauge() == core::SuitBattery{static_cast<std::uint16_t>(percent), light}, why);
    }
};

void Refuse(auto break_it, const char* why) {
    Fixture f;
    break_it(f);
    Check(!f.Read(), why);
}

}  // namespace

int main() {
    Fixture f;
    f.Shows(100, Light::Blue, "a full battery is blue");
    f.Level(301, 1000);
    f.Shows(30, Light::Blue, "blue above 300");
    f.Level(300, 1000);
    f.Shows(30, Light::Yellow, "yellow from there down");
    f.Level(150, 1000);
    f.Shows(15, Light::Red, "red from 150 down: the rings that he saw");
    f.Level(300, 3000);
    f.Shows(10, Light::Yellow, "the colour goes by the level and the number by its share, as in the game");
    f.Level(0, 1000);
    f.Shows(0, Light::Red, "empty");
    f.Inventory(0x16C4D, std::uint8_t{1});
    f.Shows(0, Light::Green, "green while the game says so");
    f.Inventory(0x16C4D, std::uint8_t{0});
    f.Level(1200, 1000);
    f.Shows(120, Light::Blue, "past the maximum");

    Refuse([](Fixture& g) { g.Inventory(0, 0x1008ull); }, "another component");
    Refuse([](Fixture& g) { g.Inventory(0x58, g.inventory.data()); }, "the inventory of somebody else");
    Refuse([](Fixture& g) { g.Inventory(0x16C58, 0x1000ull); }, "no battery there");
    Refuse([](Fixture& g) { g.Inventory(0x16C4D, std::uint8_t{7}); }, "a flag that is none");
    Refuse([](Fixture& g) { g.Level(std::numeric_limits<float>::quiet_NaN(), 1000); }, "no number");
    Refuse([](Fixture& g) { g.Level(-5, 1000); }, "below nothing");
    Refuse([](Fixture& g) { g.Level(10, 0); }, "no maximum");
    Refuse([](Fixture& g) { g.Set(g.player, 0x56D0, std::uintptr_t{0}); }, "no inventory");
    Check(!decima::ReadSuitCharge(0, Fixture::kTables), "no player");
    Check(!decima::ResolveSuitBatteryTables(), "another program has none of this");
    return 0;
}
