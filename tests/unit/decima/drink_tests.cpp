// The canteen and the wish to drink, in a stand-in for the game's memory.
#include "decima/drink.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "drink: %s\n", why);
    std::exit(1);
}

using Address = std::uintptr_t;
using Block = std::vector<std::byte>;
Address At(const Block& block) { return reinterpret_cast<Address>(block.data()); }
template <class T>
void Put(Block& block, std::size_t offset, T value) {
    Check(offset + sizeof value <= block.size(), "fixture write is in range");
    std::memcpy(block.data() + offset, &value, sizeof value);
}

struct Game {
    Block player = Block(0x5800), controller = Block(0x7600), actions = Block(0x200), plugin = Block(0x700), equipment = Block(0x400);
    Block inventory = Block(0x5000), item = Block(0x60), canteen = Block(0x200);
    decima::DrinkTables tables{0xA010, 0xB020, 0xC030, 0xD040};

    static constexpr std::size_t Row(std::size_t i) { return 0x1A30 + i * 0x60; }
    Game() {
        Put(player, 0x5658, At(controller));
        Put(player, 0x5718, At(equipment));
        Put(player, 0x56D0, At(inventory));
        Put(controller, 0, tables.controller);
        Put(controller, 0x73A0, At(actions));
        Put(controller, 0x7548, 1);
        Put(actions, 0x118, At(plugin));
        Put(plugin, 0, tables.plugin);
        Put(plugin, 0x28, At(controller));
        Put(plugin, 0x370, tables.state);
        Put(plugin, 0x624, std::uint8_t{0x40});
        Put(equipment, 0, tables.equipment);
        Put(equipment, 0xD8, At(canteen) + 0x20);
        const double place[3]{10, 20, 1};
        const float axes[9]{1, 0, 0, 0, 1, 0, 0, 0, 1};
        std::memcpy(canteen.data() + 0xE8, place, sizeof place);
        std::memcpy(canteen.data() + 0xE8 + sizeof place, axes, sizeof axes);
        Put(item, 0x50, 100);
        Carry(5, 1, 40);
    }
    void Carry(std::size_t row, std::uint8_t kind, float water) {
        Put(inventory, Row(row) + 0xA, kind);
        Put(inventory, Row(row) + 4, water);
        Put(inventory, Row(row) + 0x10, At(item));
    }
    std::optional<decima::DrinkState> Read() const { return decima::ReadDrink(At(player), tables); }
    decima::CanteenWater Water() const { return decima::ReadCanteenWater(At(player)); }
    bool Ask(bool wanted = true) const { return decima::AskToDrink(At(player), tables, wanted); }
    std::uint8_t flags() const { return static_cast<std::uint8_t>(plugin[0x624]); }
};

void Reads() {
    Game game;
    auto now = game.Read();
    Check(now && now->walks && !now->drinks && !now->asked && now->carried, "a walker with a canteen on him");
    Check(game.Water().water == 40 && game.Water().holds == 100, "what is in it and how much goes in");
    Check(now->place && now->place->position == std::array<double, 3>{10, 20, 1}, "and where it hangs");
    Put(game.plugin, 8, std::uint8_t{1});
    Check(!game.Read()->drinks, "the plugin also takes things up from the ground");
    Put(game.plugin, 0x118, std::uint8_t{3});
    Check(game.Read()->drinks, "its third phase drinks");
    Put(game.inventory, 0x4AA8, 1u);
    Check(!game.Water().holds, "a better canteen is another thing in the inventory");
    game.Carry(9, 2, 80);
    Check(game.Water().water == 80, "with its own water");
    game.Carry(9, 2, std::numeric_limits<float>::quiet_NaN());
    Check(!game.Water().holds, "water that is no number is not known");
    Put(game.equipment, 0xD8, Address{0});
    Check(game.Read() && !game.Read()->carried && !game.Read()->place, "he can be without it");
    const auto silent = [](const char* why, auto change) {
        Game other;
        change(other);
        Check(!other.Read() && !other.Ask() && other.flags() == 0x40, why);
    };
    silent("another build's controller says nothing", [](Game& g) { Put(g.controller, 0, Address{0x77}); });
    silent("nor another plugin", [](Game& g) { Put(g.plugin, 0, Address{0x77}); });
    silent("nor one of another player", [](Game& g) { Put(g.plugin, 0x28, Address{0x77}); });
    silent("nor one whose third phase is something else", [](Game& g) { Put(g.plugin, 0x370, Address{0x77}); });
    Check(!decima::ReadDrink(0, game.tables) && !decima::ReadCanteenWater(0).holds, "no player says nothing");
    Put(game.player, 0x56D0, Address{0});
    Check(game.Read() && !game.Water().holds, "and the rest is read without the inventory");
}

void Asks() {
    Game game;
    Check(game.Ask() && game.flags() == 0x41 && game.Read()->asked, "the wish is one bit, and the others stay");
    Check(!game.Ask() && game.flags() == 0x41, "once");
    Check(game.Ask(false) && game.flags() == 0x40, "and it can be taken back");
    Check(!game.Ask(false), "once");
    const auto refuses = [](const char* why, auto change) {
        Game other;
        change(other);
        Check(!other.Ask() && other.flags() == 0x40, why);
    };
    refuses("in a vehicle he does not drink", [](Game& g) { Put(g.controller, 0x7548, 14); });
    refuses("nor from an empty canteen", [](Game& g) { g.Carry(5, 1, 0); });
    refuses("nor from none", [](Game& g) { Put(g.equipment, 0xD8, Address{0}); });
    refuses("nor while he drinks", [](Game& g) { Put(g.plugin, 8, std::uint8_t{1}); Put(g.plugin, 0x118, std::uint8_t{3}); });
}

}  // namespace

int main() {
    Reads();
    Asks();
    std::puts("drink: ok");
}
