// The prompts on X, Y and B that a hand may answer, from a pad in local memory.
#include "decima/prompt_read.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <optional>
#include <tuple>
#include <vector>

namespace {

using Block = std::vector<std::byte>;
using Address = std::uintptr_t;
using core::PromptButton;
constexpr decima::RideTables kTables{0xA010, 0xB020, 0xC030, 0xD040};
constexpr Address kOther = 0xE050;  // a plugin that the reader knows nothing of

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "prompt read: %s\n", why);
    std::exit(1);
}

Address At(const Block& b) { return reinterpret_cast<Address>(b.data()); }

template <class T>
void Put(Block& b, std::size_t offset, T value) {
    Check(offset + sizeof(value) <= b.size(), "fixture write is in range");
    std::memcpy(b.data() + offset, &value, sizeof(value));
}

enum class How { Tap, Hold, AtOnce };

// He walks, and nothing is offered yet.
struct Game {
    Block player = Block(0x5700), pad = Block(0xB6C40), controller = Block(0xA530);
    Block vehicle = Block(0x68), places = Block(0x68), others = Block(0x68);
    struct Place {
        Block location = Block(0x60), resource = Block(0xC0), ui = Block(0x30);
    };
    std::array<Place, 6> site;
    std::size_t sites = 0;
    unsigned ticket = 100;

    Game() {
        Put(player, 0x56E0, At(pad));
        Put(player, 0x5658, At(controller));
        Put(controller, 0, kTables.controller);
        Put(controller, 0x7548, 1);
        Put(controller, 0x73A0, At(vehicle));
        Put(pad, 0, kTables.pad);
        Put(pad, 0x25068, At(controller));
        Owner(vehicle, kTables.plugin), Owner(places, kTables.location), Owner(others, kOther);
    }
    void Owner(Block& plugin, Address table) {
        Put(plugin, 0, table);
        Put(plugin, 0x28, At(controller));
        Put(plugin, 0x30, At(player));
        Put(plugin, 0x60, At(pad));
    }
    static constexpr std::size_t Offer(unsigned function) { return 0x48870 + function * 0x4D0; }
    static constexpr std::size_t Chosen(unsigned function) { return 0x25140 + function * 0xD8; }
    void Publish(unsigned function, unsigned key, How how, const Block& owner) {
        const std::size_t word = 0x94 + 9 * 0x30 + (function / 32) * 4;
        std::uint32_t mask = 0;
        std::memcpy(&mask, controller.data() + word, sizeof mask);
        Put(controller, word, mask | (1u << (function % 32)));
        const auto at = Offer(function);
        Put(pad, at + 1, std::uint8_t{9});
        Put(pad, at + 4, function);
        Put(pad, at + 8, key);
        Put(pad, at + 0x10, std::uint8_t(how == How::Hold));
        Put(pad, at + 0x17, std::uint8_t(how == How::Tap));
        Put(pad, at + 0x4C, ++ticket);
        Put(pad, at + 0xA8, At(owner));
        Choose(function);
    }
    void Choose(unsigned function) { std::memcpy(pad.data() + Chosen(function), pad.data() + Offer(function), 0x50); }
    // A place to use names all of it in its own data.
    Place& Use(unsigned function, unsigned key, std::uint8_t label, How how) {
        auto& place = site[sites++];
        Put(place.location, 0x40, At(place.resource));
        Put(place.resource, 0xB0, At(place.ui));
        Put(place.ui, 0x24, function);
        Put(place.ui, 0x28, unsigned(how == How::Hold));
        Put(place.ui, 0x2C, label);
        Put(pad, 0xB6844 + 4 * std::size_t{label}, key);
        Publish(function, key, how, places);
        Put(pad, Offer(function) + 0xD8, At(place.location));
        return place;
    }
    void Truck() {
        Publish(168, 5, How::Tap, vehicle);
        Put(pad, Offer(168) + 0x58, 0x3965574);
        Put(pad, Offer(168) + 0x60, 1);
        Put(pad, Offer(168) + 0xB8, 1);
        Put(pad, Offer(168) + 0xC8, std::uint64_t{0xABC});
        Choose(168);
    }
    std::optional<core::PromptList> Read() const {
        const auto offers = decima::ReadMechanicsOffers(At(player), kTables);
        return offers ? decima::ReadPrompts(At(player), kTables, *offers) : std::nullopt;
    }
    bool Is(std::initializer_list<core::Prompt> wanted) const {
        core::PromptList list;
        for (const auto& prompt : wanted) list.Add(prompt);
        return Read() == list;
    }
};

void EachOne() {
    Check(Game{}.Is({}), "nothing is offered");
    Game water;
    water.Use(331, 0x118, 4, How::Tap);
    Check(water.Is({{331, 0x118, PromptButton::Y, false, true}}), "water, by a tap of Y");
    Game hand_over;
    hand_over.Publish(181, 9, How::Hold, hand_over.others);
    Check(hand_over.Is({{181, 9, PromptButton::Y, true, true}}), "a transfer, by Y held");
    for (const unsigned key : {0x9Cu, 0x156u, 0x157u}) {
        Game board;
        board.Publish(190, key, How::Hold, board.others);
        Check(board.Is({{190, key, PromptButton::B, true, true}}), "the board, by B held");
    }
    Game repair;
    repair.Use(193, 0x48, 107, How::Hold);
    Check(repair.Is({{193, 0x48, PromptButton::B, true, true}}), "a repair, by B held");
    Game marker;
    marker.Use(332, 0x2C, 99, How::Tap);
    Check(marker.Is({{332, 0x2C, PromptButton::B, false, true}}), "a marker, by a tap of B");
    Game terminal;
    terminal.Use(191, 8, 9, How::Hold);
    Check(terminal.Is({{191, 8, PromptButton::X, true, true}}), "a terminal, by X held");
    Game truck;
    truck.Truck();
    Check(truck.Is({{168, 5, PromptButton::X, false, true}}), "a truck, by a tap of X");
}

void Together() {
    Game many;
    many.Use(332, 0x2C, 99, How::Tap);
    many.Use(331, 0x118, 4, How::Tap);
    many.Truck();
    Check(many.Is({{168, 5, PromptButton::X, false, true}, {331, 0x118, PromptButton::Y, false, true}, {332, 0x2C, PromptButton::B, false, true}}),
          "several stand in the order of X, Y and B");
    // The pad decides for each function by itself, so what else a press would do counts.
    Game cargo;
    cargo.Use(331, 0x118, 4, How::Tap);
    cargo.Publish(178, 0x30, How::Tap, cargo.others);
    Check(cargo.Is({{331, 0x118, PromptButton::Y, false, false}}), "water beside a piece of cargo on the same tap is shown and not pressed");
    Game apart;
    apart.Use(331, 0x118, 4, How::Tap);
    apart.Publish(180, 0x31, How::Hold, apart.others);
    Check(apart.Is({{331, 0x118, PromptButton::Y, false, true}}), "a hold on the same button is no matter to a tap");
    Game blow;
    blow.Use(193, 0x48, 107, How::Hold);
    blow.Publish(189, 0x32, How::AtOnce, blow.others);
    Check(blow.Is({{193, 0x48, PromptButton::B, true, false}}), "but a blow that comes with the press itself is");
    Put(blow.pad, Game::Offer(189) + 0x16, std::uint8_t{1}), blow.Choose(189);
    Check(blow.Is({{193, 0x48, PromptButton::B, true, true}}), "unless the game refuses it");
    Game two;
    two.Publish(181, 9, How::Hold, two.others);
    two.Use(331, 0x118, 4, How::Hold);
    Check(two.Is({{331, 0x118, PromptButton::Y, true, false}, {181, 9, PromptButton::Y, true, false}}), "two holds on one button: neither");
}

void Strictly() {
    for (int bad = 0; bad < 14; ++bad) {
        Game game;
        auto& place = game.Use(331, 0x118, 4, How::Tap);
        switch (bad) {
        case 0: Put(game.pad, Game::Offer(331) + 0x16, std::uint8_t{1}), game.Choose(331); break;  // refused
        case 1: Put(game.pad, Game::Chosen(331) + 0x4C, 7u); break;                                // the pad chose something else
        case 2: Put(game.places, 0, kOther); break;
        case 3: Put(game.places, 0x30, At(game.pad)); break;
        case 4: Put(game.places, 0x60, At(game.player)); break;
        case 5: Put(game.places, 0x28, At(game.player)); break;
        case 6: Put(place.ui, 0x24, 332u); break;
        case 7: Put(place.ui, 0x28, 1u); break;
        case 8: Put(place.ui, 0x2C, std::uint8_t{0xF9}); break;
        case 9: Put(game.pad, 0xB6844 + 4 * 4, 0x119u); break;
        case 10: Put(place.location, 0x40, Address{0}); break;
        case 11: Put(place.resource, 0xB0, Address{0}); break;
        case 12: Put(game.controller, 0x94 + 9 * 0x30 + (331 / 32) * 4, 0u); break;
        case 13: Put(game.controller, 0x7548, 14); break;  // he does not walk
        }
        if (!game.Is({})) std::fprintf(stderr, "case %d\n", bad);
        Check(game.Is({}), "a record that is not whole is no prompt");
    }
    for (const auto& [function, key, how] : {std::tuple{181u, 10u, How::Hold}, std::tuple{181u, 9u, How::Tap}, std::tuple{190u, 0x9Du, How::Hold}, std::tuple{190u, 0x9Cu, How::Tap}}) {
        Game game;
        game.Publish(function, key, how, game.others);
        Check(game.Is({}), "nor is another key or another way to press");
    }
    Game writes;
    writes.Use(331, 0x118, 4, How::Tap);
    Put(writes.pad, 0x2510E, std::uint8_t{1});
    Check(!writes.Read(), "a pad that is being written proves nothing");
    Put(writes.pad, 0x2510E, std::uint8_t{0});
    auto offers = decima::ReadMechanicsOffers(At(writes.player), kTables);
    Check(offers && decima::ReadPrompts(At(writes.player), kTables, *offers), "the same look when it is whole");
    offers->whole = false;
    Check(!decima::ReadPrompts(At(writes.player), kTables, *offers), "and when it is not");
}

}  // namespace

int main() {
    EachOne();
    Together();
    Strictly();
    Check(!decima::ResolvePromptText(), "a test executable must not identify as the game");
    Check(!decima::ReadPromptName(0, 5, {})[0], "and no pad has no words");
    std::puts("prompt read: ok");
}
