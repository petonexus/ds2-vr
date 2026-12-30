// Whether X would mark now, read from a stand-in laid out as the game's: player, pad, controller and their records (#154).
#include "decima/far_mark.h"

#include <windows.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numbers>
#include <optional>
#include <vector>

#include "core/pose.h"

namespace {

using Block = std::vector<char>;
using Address = std::uintptr_t;
using enum core::MarkOffer;

Address At(const Block& block) { return reinterpret_cast<Address>(block.data()); }
void Put(Block& block, std::size_t at, auto value) { std::memcpy(block.data() + at, &value, sizeof value); }
template <typename T>
T Get(const Block& block, std::size_t at) {
    T value{};
    std::memcpy(&value, block.data() + at, sizeof value);
    return value;
}
void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "far mark offer: %s\n", why);
    std::exit(1);
}

struct Game {
    Block player = Block(0x5800), pad = Block(0x25140 + 213 * 0xD8), controller = Block(0x7600), actions = Block(8), page = Block(8);
    decima::RideTables tables{100, 200, 300};
    Game() {
        Put(player, 0x56E0, At(pad));
        Put(player, 0x5658, At(controller));
        Put(pad, 0, Address{100});
        Put(controller, 0, Address{200});
        Put(controller, 0x73A0, At(actions));
        Put(controller, 0x5B40, At(page));
        Put(page, 5, std::uint8_t{2});
        List(169);
    }
    void List(unsigned function) {
        const auto at = 0x94 + 2 * 0x30 + function / 32 * 4;
        Put(controller, at, Get<unsigned>(controller, at) | (1u << (function % 32)));
    }
    void Offer(unsigned function, unsigned words, bool refused = false, std::uint8_t on = 2) {
        const auto at = 0x25140 + function * 0xD8;
        Put(pad, at + 1, on);
        Put(pad, at + 4, function);
        Put(pad, at + 8, words);
        Put(pad, at + 0x16, std::uint8_t{refused});
    }
    std::optional<decima::MarkReading> Read() const { return decima::ReadMarkOffer(At(player), tables); }
    core::MarkOffer Says() const { return Read().value().offer; }
};

void Offers() {
    Game g;
    Check(g.Says() == None && !g.Read()->words, "with nothing published X marks nothing");
    for (const unsigned words : {0x2Cu, 0x2Du, 0x150u}) {
        g.Offer(169, words);
        Check(g.Says() == Ready, "the words of the mark");
        g.Offer(169, words, true);
        Check(g.Says() == Refused, "and the same while the view stands on nothing");
    }
    g.Offer(169, 0x2C);
    for (const unsigned other : {204u, 208u, 209u, 210u, 211u, 212u}) {  // building angle and the Higgs actions
        g.Offer(other, 0x11);
        Check(g.Says() == Ready, "a special action missing from the current button mask leaves X free");
        g.List(other);
        Check(g.Says() == None && g.Read()->other == other, "a second action on the same short X prevents a mark");
        g.Offer(other, 0x11, true);
        Check(g.Says() == Ready, "a disabled special action leaves X free");
        g.Offer(other, 0x11, false, 3);
        Check(g.Says() == Ready, "a special action of another page leaves X free");
        g.Offer(other, 0x11);
        const auto at = 0x25140 + other * 0xD8;
        Put(g.pad, at + 0x10, std::uint8_t{1});
        Put(g.pad, at + 0x18, .5f);
        Check(g.Says() == Ready, "a long hold alone cannot fire on a short X");
        Put(g.pad, at + 0x17, std::uint8_t{1});
        Check(g.Says() == None, "a long hold with a tap still competes for X");
        g.Offer(other, 0);
    }
    for (const unsigned other : {163u, 168u, 173u, 191u, 192u, 194u, 198u}) {  // light, ride, ship, use, act, step up, rest
        g.Offer(other, 0x11);
        Check(g.Says() == None && g.Read()->other == other, "what shares the button keeps the mark away");
        g.Offer(other, 0x11, true);
        Check(g.Says() == None, "also when the game refuses it now");
        g.Offer(other, 0x11, false, 3);
        Check(g.Says() == Ready, "but not a record that another page of buttons left behind");
        g.Offer(other, 0);
    }
    // He may rest here too, by a hold. The press of a mark is too short for that.
    g.Offer(198, 0x11);
    const auto rest = 0x25140 + 198 * 0xD8;
    Put(g.pad, rest + 0x10, std::uint8_t{1});
    Put(g.pad, rest + 0x18, .5f);
    Check(g.Says() == Ready && !g.Read()->other, "what wants a hold does not keep the mark away");
    Put(g.pad, rest + 0x18, .1f);
    Check(g.Says() == None, "unless the press is as long as that hold");
    Put(g.pad, rest + 0x18, .5f);
    Put(g.pad, rest + 0x17, std::uint8_t{1});
    Check(g.Says() == None, "or a tap does it too");
    g.Offer(198, 0);
    g.Offer(169, 0x59);
    Check(g.Says() == None, "other words are another command");
    g.Offer(169, 0x2C, false, 3);
    Check(g.Says() == None, "a mark of another page is none");
    g.Offer(169, 0x2C);
    Put(g.controller, 0x94 + 2 * 0x30 + 5 * 4, 0u);
    Check(g.Says() == None && !g.Read()->listed, "nor is one that the page has no button for");
    g.List(169);
    Check(g.Says() == Ready, "the stand-in is right again");
    Put(g.pad, 0x2510E, std::uint8_t{1});
    Check(!g.Read(), "while the game writes its list nothing is known");
    Put(g.pad, 0x2510E, std::uint8_t{0});
    Put(g.pad, 0, Address{101});
    Check(!g.Read(), "another table is no pad");
}

void Modules() {
    Block module(0x100);
    Put(module, 0, Address{700});
    Check(!decima::OfferMark(module.data(), 701) && !module[0xF4], "another module is left alone");
    Check(!decima::OfferMark(module.data(), 0) && !decima::OfferMark(nullptr, 700), "nor anything without a module");
    Check(decima::OfferMark(module.data(), 700) && module[0xF4] == 1 && !module[0xF3] && !module[0xF5], "the forced first person gets the yes, one byte");
    Check(!decima::OfferMark(module.data(), 700), "the player's own had it already");
    module[0xF4] = 0;
    int rider = 0, other = 0;
    Put(module, 0x18, &rider);
    Check(!decima::OfferMark(module.data(), 700, &other) && !module[0xF4], "a different rider's module stays untouched");
    Check(decima::OfferMark(module.data(), 700, &rider) && module[0xF4] == 1, "the visor offers marks for its own rider");
}

void Turns() {
    constexpr float kDegree = std::numbers::pi_v<float> / 180;
    Block module(0x20), mode(0x2300);
    Put(module, 0, Address{700});
    Put(mode, 0x770, At(module));
    Put(mode, 0x780, std::uint16_t{176});
    Put(mode, 0xF90, decima::CameraLook{0, 0});
    const core::Quat level{0, 0, 0, 1};
    Put(mode, 0xFF0, level);
    const auto look = decima::CameraLook{30 * kDegree, 90 * kDegree};
    Check(!decima::TurnLook(mode.data(), 701, look), "only the first person's own mode is turned");
    const auto turn = decima::TurnLook(mode.data(), 700, look);
    Check(turn.has_value(), "it is turned on foot");
    const auto ahead = core::Rotate(Get<core::Quat>(mode, 0xFF0), {0, 1, 0});  // the game's ahead is +Y, and up is +Z
    Check(std::abs(ahead.x + std::cos(30 * kDegree)) < 1e-4f && std::abs(ahead.y) < 1e-4f && std::abs(ahead.z - .5f) < 1e-4f,
          "a quarter turn to the left and 30 degrees up: the west, and half as high");
    const auto side = core::Rotate(Get<core::Quat>(mode, 0xFF0), {1, 0, 0});
    Check(std::abs(side.z) < 1e-4f, "and never on its side");
    decima::PutLookBack(mode.data(), *turn);
    Check(!std::memcmp(mode.data() + 0xFF0, &level, sizeof level), "it comes back as it was");
    Put(mode, 0x780, std::uint16_t{190});
    Check(!decima::TurnLook(mode.data(), 700, look), "an unknown camera set cannot mark");
    Put(mode, 0x780, std::uint16_t{176});
    Put(mode, 0xFF0, core::Quat{0, 0, 0, 2});
    Check(!decima::TurnLook(mode.data(), 700, look) && Get<core::Quat>(mode, 0xFF0).w == 2, "what is no turn is not written over");

    Put(mode, 0x2200, std::array<double, 3>{1, 2, 3});
    Put(mode, 0x2113, std::uint8_t{1});
    const auto looked = decima::ReadLookedAt(mode.data());
    Check(looked && looked->found && looked->place[2] == 3, "what the view stands on");
}

void RideTurns() {
    Game game;
    Block module(0x20), mode(0x2E30), component(0x448), parameters(0x600);
    const auto* rider = game.player.data();
    constexpr unsigned subject = 4, driving = 1u << 31;
    Put(game.player, 0x56C8, At(parameters));
    Put(module, 0, Address{700});
    Put(module, 0x10, std::uint8_t{6});
    Put(module, 0x18, rider);
    Put(mode, 0x770, At(module));
    Put(mode, 0x2E28, At(component));
    const core::Quat before{0, 0, .6f, .8f};
    Put(mode, 0xFF0, before);
    const auto unchanged = [&] { return !std::memcmp(mode.data() + 0xFF0, &before, sizeof before); };
    const decima::CameraLook look{0, std::numbers::pi_v<float> / 2};
    const auto turn = [&] { return decima::TurnLook(mode.data(), 700, look, rider); };
    for (const auto set : {181, 182, 183, 187}) {
        Put(mode, 0x780, static_cast<std::uint16_t>(set));
        Put(game.controller, 0x7548, 14u);
        Put(parameters, 0x5D0, subject | driving);
        Check(!decima::TurnLook(mode.data(), 700, look), "a walking request cannot turn a vehicle ray");
        Check(!decima::TurnLook(mode.data(), 701, look, rider), "a different module cannot turn it");
        Check(!decima::TurnLook(mode.data(), 700, look, module.data()), "the camera belongs to another rider");
        Put(component, 0x440, At(module));
        Check(!turn() && unchanged(), "a scene using the player's camera has no visor");
        Put(component, 0x440, Address{});
        const auto turned = turn();
        Check(turned.has_value(), "a local rider can aim a mark");
        const auto ahead = core::Rotate(Get<core::Quat>(mode, 0xFF0), {0, 1, 0});
        Check(std::abs(ahead.x + 1) < 1e-4f && std::abs(ahead.y) < 1e-4f, "the ray follows the gaze independently of the vehicle");
        decima::PutLookBack(mode.data(), *turned);
        Check(unchanged(), "the vehicle gets its exact turn back");
        Put(parameters, 0x5D0, driving);
        Check(!turn(), "driving alone is insufficient without first person");
        Put(parameters, 0x5D0, subject);
        Check(!turn(), "the driving flag has gone");
        Put(game.controller, 0x7548, 1u);
        Check(!turn(), "an old camera set after dismount is no ride");
        Put(parameters, 0x5D0, subject | driving);
        Check(!turn() && unchanged(), "stale flags after dismount cannot authorize a mark");
    }
    Put(game.controller, 0x7548, 14u);
    game.Offer(169, 0x2C);
    game.Offer(168, 0x11);
    const auto dismount = 0x25140 + 168 * 0xD8;
    Put(game.pad, dismount + 0x10, std::uint8_t{1});
    Put(game.pad, dismount + 0x18, .5f);
    Put(game.pad, dismount + 0x17, std::uint8_t{1});
    Check(game.Says() == None && game.Read()->other == 168, "a tap that could dismount cannot place a mark");
    game.Offer(168, 0);
    Check(game.Says() == Ready, "the marker is available again when X is free");

    Put(mode, 0x780, std::uint16_t{190});
    Check(!turn(), "an unknown seat cannot turn the ray");
    Put(mode, 0x780, std::uint16_t{176});
    Check(!turn() && unchanged(), "a vehicle request cannot fall back to a walking camera");
    Put(game.player, 0, reinterpret_cast<Address>(GetModuleHandleW(nullptr)) + 0x3233158);
    Put(game.controller, 0x7548, 29u);
    const auto floating = turn();
    Check(floating && !unchanged(), "the local floating carrier uses a walking camera");
    decima::PutLookBack(mode.data(), *floating);
    Put(game.controller, 0x7548, 1u);
    Check(!turn() && unchanged(), "the same camera after dismount cannot mark for the carrier");
}

void Kept() {
    Block keeper(0x7630), list(100 * 0x70);
    Put(keeper, 0x7620, At(list));
    const std::array<double, 3> place{100, 200, 5};
    const auto keep = [&](std::size_t mark, float x, float y, float z, std::uint8_t used) {
        Put(list, mark * 0x70 + 0x10, std::array{x, y, z});
        Put(list, mark * 0x70 + 0x30, used);
    };
    Check(decima::ReadMarks(At(keeper), place)->count == 0, "a list with nothing in use has no mark");
    keep(0, 0, 0, 0, 1);
    keep(7, 100, 199, 5, 2);
    keep(99, 100, 203, 5, 3);
    const auto marks = decima::ReadMarks(At(keeper), place);
    Check(marks && marks->count == 2 && marks->nearest[1] == 203, "the nearest of those in use, up to the last of the hundred");
    std::array<std::array<float, 3>, 100> places{};
    Check(decima::ReadMarkPlaces(At(keeper), places) == 2 && (places[0][1] == 203 || places[1][1] == 203), "and where each of them stands");
    Check(decima::ReadMarkPlaces(At(keeper), std::span(places).first(1)) == 1 && decima::ReadMarkPlaces(0, places) == 0, "as many as there is room for");
    Check(!decima::ReadMarks(0, place), "without the keeper nothing is known");
    Put(keeper, 0x7620, Address{1});
    Check(!decima::ReadMarks(At(keeper), place), "an unreadable list cannot establish an empty baseline for a compass mark");
    Check(decima::ReadMarkPlaces(At(keeper), places) == 0, "an unreadable list still draws no marks");
}

}  // namespace

int main() {
    Kept();
    Offers();
    Modules();
    Turns();
    RideTurns();
    std::puts("far mark offer: ok");
}
