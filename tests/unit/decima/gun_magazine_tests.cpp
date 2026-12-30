// The loose magazines of a gun, on a gun laid out as the game's, with functions that do to it what the game's do.
#include "decima/gun_magazine.h"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

using Address = std::uintptr_t;

void Check(bool ok, const char* message) {
    if (ok) return;
    std::fprintf(stderr, "gun magazine: %s\n", message);
    std::exit(1);
}

template <std::size_t N>
struct Object {
    std::array<std::byte, N> bytes{};
    Address at() const { return reinterpret_cast<Address>(bytes.data()); }
    void Put(std::size_t offset, auto value) {
        Check(offset <= N && sizeof value <= N - offset, "field lies within the object");
        std::memcpy(bytes.data() + offset, &value, sizeof value);
    }
    template <typename T>
    T Get(std::size_t offset) const {
        T value;
        std::memcpy(&value, bytes.data() + offset, sizeof value);
        return value;
    }
};

struct Fixture;
Fixture* g_game;  // the calls below stand in for functions of the game, which know their objects by address

struct Fixture {
    decima::MagazineTables tables{{21, 22, 23, {31, 32, 0, 34}}, 41, {}};
    Object<0x3000> weapon;
    Object<0x700> behavior;
    Object<0x40> resource;
    Object<0x108> magazine;
    Object<0x200> parameters;
    Object<0x10> mode;
    Object<0x160> rules;
    std::array<Object<0x3F0>, 2> loose;
    Object<0x120> mover;
    std::array<float, 20> link{};
    Address player = 0x7000;
    std::string calls;

    Fixture() {
        g_game = this;
        weapon.Put(0, tables.ammo.weapon);
        weapon.Put(0x21C0, behavior.at());
        weapon.Put(0x2190, behavior.at());
        weapon.Put(0x2180, parameters.at());
        weapon.Put(0xE8, std::array{100.0, 200.0, 30.0});
        behavior.Put(0, tables.ammo.behaviors[0]);
        behavior.Put(0x50, weapon.at());
        behavior.Put(0x30, resource.at());
        behavior.Put(0x59C, std::int32_t{4});
        behavior.Put(0x5B0, mode.at());
        behavior.Put(0x624, std::uint32_t{0});
        behavior.Put(0x628, std::uint32_t{90});
        resource.Put(0x30, magazine.at());
        magazine.Put(0, tables.resource);
        magazine.Put(0xE8, std::uint64_t{5});
        parameters.Put(0x1BE, std::uint64_t{6});
        mode.Put(8, rules.at());
        rules.Put(0, tables.ammo.parameters);
        rules.Put(0xD8, std::uint32_t{30});
        tables.calls = {
            [](void*) { g_game->calls += "make "; g_game->Make(); },
            [](void*) { g_game->calls += "take_back "; g_game->behavior.Put(0x590, std::uint32_t{0}); },
            [](void* m) { g_game->calls += g_game->Name(m) + "seat "; },
            [](void* m) { g_game->calls += g_game->Name(m) + "drop "; },
            [](void* m, void* parent, const void* joint) {
                Check(reinterpret_cast<Address>(parent) == g_game->player &&
                      reinterpret_cast<Address>(joint) == g_game->parameters.at() + 0x1B6, "held by the joint that the weapon names");
                g_game->calls += g_game->Name(m) + "hold ";
            },
            [](void* m, const void* link) {
                Check(reinterpret_cast<Address>(m) == g_game->mover.at(), "the mover of the fresh one");
                std::memcpy(g_game->link.data(), link, sizeof g_game->link);
                g_game->calls += "link ";
            },
            [](void* m, bool hide) { g_game->calls += g_game->Name(m) + (hide ? "hide " : "show "); },
            [](void*, std::int32_t part, bool visible) {
                Check(part == 4, "the part that is the gun's magazine");
                g_game->calls += visible ? "part_on " : "part_off ";
            },
            [](void*) { g_game->calls += "load "; },
            [](void*) { g_game->calls += "drum "; }};
    }
    std::string Name(void* m) const { return reinterpret_cast<Address>(m) == loose[0].at() ? "empty_" : "fresh_"; }
    void Make() {
        for (std::size_t i = 0; i < 2; ++i) {
            loose[i].Put(0, tables.ammo.magazine);
            loose[i].Put(0x3D0, weapon.at());
            loose[i].Put(0x3D8, behavior.at());
            loose[i].Put(0x3E0, std::uint32_t(i));
            loose[i].Put(0xE8, std::array{100.1, 200.1, 30.2});
            behavior.Put(0x550 + i * 0x20, loose[i].at() + 0x20);
        }
        behavior.Put(0x590, std::uint32_t{2});
    }
    std::optional<decima::GunMagazine> Read() const {
        return decima::ReadGunMagazine(behavior.bytes.data(), decima::Gun{weapon.at(), 19, 4}, tables);
    }
};

void ReadsTheGun() {
    Fixture f;
    auto gun = f.Read();
    Check(gun && gun->dry && gun->spare && !gun->full && gun->reserve == 90 && gun->part == 4 && !gun->loose[0], "a dry gun with reserve");
    f.behavior.Put(0x624, std::uint32_t{30});
    f.behavior.Put(0x628, std::uint32_t{0});
    gun = f.Read();
    Check(gun && !gun->dry && gun->spare && gun->full, "a full gun");
    f.behavior.Put(0x624, std::uint32_t{0});
    gun = f.Read();
    Check(gun && gun->dry && !gun->spare, "nothing left at all");
    f.rules.Put(0x155, std::uint8_t{1});
    Check(f.Read()->spare, "an endless reserve is something left");
    f.rules.Put(0x154, std::uint8_t{1});
    Check(!f.Read()->dry, "an endless magazine never runs dry");
    f.Make();
    gun = f.Read();
    Check(gun && gun->loose[0] == f.loose[0].at() && gun->loose[1] == f.loose[1].at() && gun->at_gun, "both loose magazines, at the gun");
    f.loose[0].Put(0xE8, std::array{0.0, 0.0, 0.0});
    Check(!f.Read()->at_gun, "a piece at the end of the world is not at the gun");
    gun = f.Read();
    Check(decima::InUse(*gun), "the mode that was read is the one in use");
    Object<0x700> other;
    f.weapon.Put(0x21C0, other.at());
    Check(!decima::InUse(*gun), "the other fire mode is not");
}

void LeavesOtherGunsAlone() {
    const auto refuses = [](const char* why, auto change) {
        Fixture f;
        change(f);
        Check(!f.Read(), why);
    };
    refuses("a behaviour of another type", [](Fixture& f) { f.behavior.Put(0, Address{33}); });
    refuses("a behaviour without a table", [](Fixture& f) { f.behavior.Put(0, Address{0}); });
    refuses("a behaviour of another weapon", [](Fixture& f) { f.behavior.Put(0x50, f.parameters.at()); });
    refuses("a weapon of another type", [](Fixture& f) { f.weapon.Put(0, Address{99}); });
    refuses("a weapon that is changing its mode", [](Fixture& f) { f.weapon.Put(0x21CC, std::uint32_t{1}); });
    refuses("a mode out of range", [](Fixture& f) { f.weapon.Put(0x21CC, std::uint32_t{7}); });
    refuses("a gun without a magazine of its own", [](Fixture& f) { f.resource.Put(0x30, Address{0}); });
    refuses("a resource of another type", [](Fixture& f) { f.magazine.Put(0, Address{99}); });
    refuses("a magazine with no place on the gun", [](Fixture& f) { f.magazine.Put(0xE8, std::uint64_t{0}); });
    refuses("a weapon that names no hand for it", [](Fixture& f) { f.parameters.Put(0x1BE, std::uint64_t{0}); });
    refuses("a gun whose magazine is no part of its mesh", [](Fixture& f) { f.behavior.Put(0x59C, std::int32_t{-1}); });
    refuses("more rounds than fit", [](Fixture& f) { f.behavior.Put(0x624, std::uint32_t{31}); });
    refuses("rules of another type", [](Fixture& f) { f.rules.Put(0, Address{99}); });
    refuses("one loose magazine alone", [](Fixture& f) { f.Make(); f.behavior.Put(0x590, std::uint32_t{1}); });
    refuses("a loose magazine of another weapon", [](Fixture& f) { f.Make(); f.loose[1].Put(0x3D0, f.player); });
    refuses("a loose magazine of another type", [](Fixture& f) { f.Make(); f.loose[0].Put(0, Address{99}); });
    refuses("the two in the wrong places", [](Fixture& f) { f.Make(); f.loose[0].Put(0x3E0, std::uint32_t{1}); });
}

void TakesTheGamesOwnSteps() {
    Fixture f;
    Check(decima::LoosenMagazine(*f.Read(), f.tables) && f.calls == "make empty_seat ", "the empty one takes the place of the gun's own");
    f.calls.clear();
    decima::DropMagazine(*f.Read(), f.tables);
    decima::TakeMagazine(*f.Read(), f.player, f.tables);
    Check(f.calls == "empty_drop fresh_hold ", "it falls, and the fresh one goes into the hand");
    f.calls.clear();
    decima::PutMagazineAway(*f.Read(), f.tables);
    Check(f.calls == "fresh_hide part_off ", "out of the hand the gun still shows none");
    f.calls.clear();
    decima::SeatMagazine(*f.Read(), f.tables);
    Check(f.calls == "fresh_seat load take_back ", "seated, loaded by the game, and the pieces given back");
    f.calls.clear();
    f.behavior.Put(0x624, std::uint32_t{30});
    f.Make();
    decima::SeatMagazine(*f.Read(), f.tables);
    Check(f.calls == "fresh_seat take_back ", "a full gun is not loaded again");
    f.calls.clear();
    decima::RestoreMagazine(*f.Read(), f.tables);
    Check(f.calls == "take_back ", "whole again at once");

    Fixture none;
    none.tables.calls.make = [](void*) { g_game->calls += "make "; };
    Check(!decima::LoosenMagazine(*none.Read(), none.tables) && none.calls == "make take_back ", "a gun that makes none is left whole");
    none.calls.clear();
    decima::DropMagazine(*none.Read(), none.tables);
    decima::TakeMagazine(*none.Read(), none.player, none.tables);
    decima::PutMagazineAway(*none.Read(), none.tables);
    Check(none.calls.empty(), "no call is made for a piece that is not there");
}

void LoadsARevolver() {
    Fixture f;
    f.behavior.Put(0, Address{33});
    f.behavior.Put(0x30, Address{0});
    f.behavior.Put(0x59C, std::int32_t{-1});
    Check(!f.Read(), "a revolver that this build loads in another way keeps the game's reload");
    f.tables.drum = 33;
    const auto gun = f.Read();
    Check(gun && gun->drum && gun->dry && gun->spare && gun->reserve == 90 && !gun->loose[0], "known, it needs no magazine to be read");
    decima::DropMagazine(*gun, f.tables);
    decima::TakeMagazine(*gun, f.player, f.tables);
    decima::PutMagazineAway(*gun, f.tables);
    decima::RestoreMagazine(*gun, f.tables);
    Check(f.calls.empty(), "nothing of it comes loose or goes back");
    decima::SeatMagazine(*gun, f.tables);
    Check(f.calls == "drum ", "its own way of loading, and nothing else");
    f.behavior.Put(0x624, std::uint32_t{30});
    decima::SeatMagazine(*f.Read(), f.tables);
    Check(f.calls == "drum ", "a full one asks for nothing");
}

void MeasuresOnlySettledMagazineJoints() {
    Fixture f;
    f.Make();
    const auto read = f.Read();
    Check(read && read->at_gun, "the empty piece is near its owner");
    for (bool in_hand : {false, true}) {
        auto& piece = f.loose[in_hand ? 1 : 0];
        piece.Put(0xC0, f.mover.at());
        piece.Put(0x3A0, std::uint32_t{2});
        piece.Put(0x98, std::uint64_t{2});
        const auto follows = [&] { return decima::OnMagazineJoint(*read, in_hand); };
        f.mover.Put(0xD0, in_hand ? std::array<std::uint64_t, 2>{5, 0} : std::array<std::uint64_t, 2>{0, 6});
        Check(!follows(), "visible and attached to the other joint is insufficient");
        f.mover.Put(0xD0, in_hand ? std::array<std::uint64_t, 2>{0, 6} : std::array<std::uint64_t, 2>{5, 0});
        piece.Put(0x350, f.player);
        Check(!follows(), "the parent has not settled yet");
        piece.Put(0x350, Address{0});
        Check(follows(), "the live mover names the expected joint");
        piece.Put(0x98, std::uint64_t{0});
        Check(!follows(), "hidden spare or empty is no reference");
        piece.Put(0x98, std::uint64_t{2});
        piece.Put(0x3A0, std::uint32_t{3});
        Check(!follows(), "a falling piece has already left the gun");
    }
    f.loose[1].Put(0x3A0, std::uint32_t{2});
    f.weapon.Put(0x21C0, f.parameters.at());
    Check(!decima::OnMagazineJoint(*read, true) && f.calls.empty(), "a mode switch invalidates the measurement without a game call");
}

void PlacesItInThePalm() {
    Fixture f;
    f.Make();
    const core::Pose place{{0, 0, .70710678f, .70710678f}, {.01f, .02f, .03f}};  // a quarter turn about Z
    const auto placed = [&] { return decima::PlaceMagazine(*f.Read(), place, f.tables); };
    Check(!placed() && f.calls.empty(), "nothing without a mover");
    f.loose[1].Put(0xC0, f.mover.at());
    f.loose[1].Put(0x3A0, std::uint32_t{2});
    Check(!placed() && f.calls.empty(), "nor while it follows another joint, as before the game has attached it");
    f.mover.Put(0xD8, std::uint64_t{6});
    f.loose[1].Put(0x350, f.player);
    Check(!placed(), "nor while the game still has to attach it");
    f.loose[1].Put(0x350, Address{0});
    f.loose[1].Put(0x3A0, std::uint32_t{3});
    Check(!placed() && f.calls.empty(), "nor a falling one");
    f.loose[1].Put(0x3A0, std::uint32_t{2});
    Check(placed() && f.calls == "link ", "on the joint that the weapon names it goes to its place");
    std::uint64_t joint = 0;
    std::memcpy(&joint, &f.link[2], sizeof joint);
    const std::array<float, 16> rows{0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, .01f, .02f, .03f, 1};
    bool same = joint == 6;
    for (std::size_t i = 0; i < rows.size(); ++i) same &= std::abs(f.link[4 + i] - rows[i]) < 1e-5f;
    Check(same, "the same joint, the axes in rows and the place after them");
}

void NothingWithoutTheGame() {
    int asked = 0;
    Check(!decima::ResolveMagazineTables([](void* count, const decima::Signature&) -> void* { ++*static_cast<int*>(count); return nullptr; },
                                         &asked), "another program has no such functions");
}

}  // namespace

int main() {
    ReadsTheGun();
    LeavesOtherGunsAlone();
    TakesTheGamesOwnSteps();
    LoadsARevolver();
    MeasuresOnlySettledMagazineJoints();
    PlacesItInThePalm();
    NothingWithoutTheGame();
}
