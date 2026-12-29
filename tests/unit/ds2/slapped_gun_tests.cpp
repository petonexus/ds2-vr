// A slap on what he holds as cargo: a gun of his goes onto the back by the game's own stow and is then asked for, and all else stays.
#include "ds2/gun_slap.h"

#include <cstdint>
#include <string_view>

#include "cargo_game.h"
#include "decima/gun_aim.h"

using namespace cargo_game;

namespace {

constexpr std::uint64_t kGun = 0x51, kParcel = 0x52;

struct Slap : Session {
    Block parent{0x110}, attack{0x150}, inventory{0x1900}, weapon{0x2190}, model{0x200};
    Block entry{0x118}, row{8}, list{8};
    Address back = game.slots.at() + 2 * 0x1D0;
    decima::GunTables tables{Field<Address>(game.controller.at()), 0x200, 0};
    decima::GunSelector selector;
    Piece *held, *gun;
    int stows = 0;

    explicit Slap(std::uint64_t id = kGun) {
        game.Set(2, true);  // the player's own camera, in first person
        Field<Address>(game.controller.at(), 0x73A0) = parent.at();
        Field<Address>(parent.at(), 0x108) = attack.at();
        Field<Address>(attack.at()) = tables.attack;
        Field<Address>(attack.at(), 0x68) = inventory.at();
        Field<Address>(weapon.at(), 0x2180) = model.at();
        Field<std::uint16_t>(weapon.at(), 0x2188) = 43;
        Field<std::uint8_t>(model.at(), 0x39) = 1;  // a firearm
        gun = &game.Add(kGun, kNormal, {5, 5, 0});
        held = id == kGun ? gun : &game.Add(id, kNormal, {0, 0, 1});
        Field<Address>(inventory.at(), 0xC0 + 0x40 * 2 + 0x20) = weapon.at();
        Field<Address>(inventory.at(), 0xC0 + 0x40 * 2 + 0x28) = gun->info.at();
        game.stows = [this](Hand& hand, std::uint8_t kind) {
            ++stows;
            Check(kind == decima::kBackSlot, "it is asked onto the back");
            Field<std::uint8_t>(hand.holding.at(), 0xCC) |= 2;
            Field<std::uint8_t>(hand.holding.at(), 0x138) = kind;
            return true;
        };
        controllers[0].at = {-.40f, .3f, 1.2f};
        controllers[1].grip = 1;
        game.Place(game.hands[1], held);
        Run(60);
    }
    void Run(int frames) {
        for (int i = 0; i < frames; ++i) Frame(11), Draw();
    }
    bool Draw() {
        ds2::HandsNow hands{game.player.at(), body.Frame()};
        hands.held.emplace();
        hands.held->action = 1;
        hands.held->flags[0] = 4;
        return ds2::DrawSlappedGun(GetTickCount64(), hands, selector, tables, true);
    }
    void Strike() {  // 2 metres a second, onto the piece
        for (int i = 0; i < 25; ++i) controllers[0].at.x += .022f, Run(1);
        Run(12);
    }
    // The end of the game's own stow.
    void Arrive() {
        auto& hand = game.hands[1];
        Field<std::uint8_t>(hand.holding.at(), 0xCC) = 0;
        Field<std::uint64_t>(hand.holding.at(), 0xD0) = decima::kNoPiece;
        game.Place(hand, nullptr);
        hand.catching = false;
        game.Set(Game::kCatch, false);
        Field<std::int32_t>(back, 0x10) = 1;
        Field<Address>(back, 0x18) = row.at();
        Field<Address>(row.at()) = entry.at();
        Field<std::uint16_t>(back, 0x20) = Field<std::uint16_t>(back, 0x24) = 1;
        Field<std::int32_t>(entry.at(), 0x108) = 1;
        Field<Address>(entry.at(), 0x110) = list.at();
        Field<Address>(list.at()) = held->info.at();
        Field<Address>(held->info.at(), 0x98) = back;
    }
    bool Logged(std::string_view text) { return game.log.find(text) != std::string::npos; }
};

void Gun() {
    g_case = "a gun";
    Slap s;
    Check(!s.stows, "nothing while he only holds it");
    s.Strike();
    Check(s.stows == 1 && s.Logged("goes onto his back"), "a slap puts it on his back, by the closed hand");
    s.Arrive();
    s.Run(60);
    Check(!s.Logged("did not offer"), "then it is asked for, for as long as the game may take to offer it");
    s.Run(60);
    Check(s.Logged("the game did not offer to draw it"), "and given up after a second, the gun on his back");
    Check(s.held->slot() == s.back && s.stows == 1, "where it stays");
}

void Parcel() {
    g_case = "no gun";
    Slap s(kParcel);
    s.Strike();
    s.Run(60);
    Check(!s.stows && s.Logged("no gun of his") && s.held->slot() == s.game.hands[1].slot, "anything else stays in the hand");
}

void Refused() {
    g_case = "a full back";
    Slap s;
    s.game.fits = [](std::uint8_t kind) { return kind != decima::kBackSlot; };
    s.Strike();
    s.Run(60);
    Check(!s.stows && s.Logged("the back does not take it") && s.held->slot() == s.game.hands[1].slot, "the gun stays in the hand");
    s.controllers[1].grip = 0;
    s.Run(60);
    s.controllers[1].grip = 1;
    s.Run(5);
    Check(!s.Logged("is drawn"), "and nothing comes of it later");
}

}  // namespace

int main() {
    Gun();
    Parcel();
    Refused();
}
