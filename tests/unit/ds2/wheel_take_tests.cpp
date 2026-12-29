// An item chosen with X in the wheel of tools goes from the player's load into his open right hand, and is thrown from there.
#include "ds2/wheel_take.h"

#include <string>

#include "cargo_game.h"

using namespace cargo_game;

namespace {

constexpr std::uint64_t kLadder = 0x51;

struct Wheel : Session {
    Piece& ladder;
    Wheel() : ladder(game.Add(kLadder, kNormal, {0, 0, 1})) {
        game.Set(2, true);  // the player's own camera, in first person
        MoveToSlot(0, ladder.info.at(), decima::kLeftWaistSlot, 1);
        Check(ladder.slot() != 0 && !InHand(), "the ladder is packed");
        Frames(5);
    }
    bool InHand() const { return ladder.slot() == game.hands[1].slot; }
    void Frames(int count) { for (int i = 0; i < count; ++i) Frame(11); }
    void Ask(std::uint64_t id = kLadder) { ds2::TakeFromWheel(GetTickCount64(), game.player.at(), ladder.info.at(), id); }
};

void Carries() {
    g_case = "carries";
    Wheel w;
    w.Ask();
    w.Frames(2);
    Check(w.InHand(), "the right hand has the ladder");
    Check(ds2::TakeCargoFeel()[1] == ds2::CargoFeel::Taken, "and feels it");
    w.Frames(200);
    Check(w.InHand(), "an open hand keeps it, for he has not closed on it yet");
    w.controllers[1].grip = 1;
    w.Frames(20);
    Check(w.InHand(), "he closes on it");
    w.controllers[1].grip = 0;
    w.Frames(60);
    Check(!w.ladder.slot(), "and lets it go into the world as he opens");
    w.Frames(100);
    Check(!w.ladder.slot(), "it does not come back");
}

// The wheel holds both hands back until X closes it. The game may take several frames to give them back.
void ComesBack() {
    for (const int gone : {0, 4, 7, 10, 30}) {
        g_case = "a hand that comes back";
        Wheel w;
        for (auto& hand : w.controllers) hand.tracked = false;
        w.Frames(3);
        w.Ask();
        w.Frames(gone);
        Check(!w.InHand(), "nothing comes into a hand that the game does not have");
        for (auto& hand : w.controllers) hand.tracked = true;
        w.Frames(3);
        Check(w.InHand(), "it is there as soon as the hand is back from the wheel");
        Check(w.game.log.find("wheel: X put the item into the right hand") != std::string::npos, "and the log says so");
    }
    g_case = "a hand that stays away";
    Wheel w;
    for (auto& hand : w.controllers) hand.tracked = false;
    w.Frames(3);
    w.Ask();
    w.Frames(50);
    for (auto& hand : w.controllers) hand.tracked = true;
    w.Frames(20);
    Check(!w.InHand(), "after half a second he wants something else");
    Check(w.game.log.find("wheel: X brings nothing, for the hand did not come back") != std::string::npos, "and the log says why");
}

void Refuses() {
    const auto stays = [](const char* what, auto&& change, std::uint64_t id = kLadder) {
        g_case = what;
        Wheel w;
        const auto packed = w.ladder.slot();
        change(w);
        w.Ask(id);
        w.Frames(3);
        Check(w.ladder.slot() == packed, "nothing moves");
    };
    stays("another piece", [](Wheel&) {}, 0x52);
    stays("a full hand", [](Wheel& w) {
        auto& other = w.game.Add(0x77, kNormal, {0, 0, 1});
        w.game.Place(w.game.hands[1], &other);
        w.Frames(3);
    });
    stays("no room", [](Wheel& w) { w.game.fits = [](std::uint8_t) { return false; }; });
    stays("third person", [](Wheel& w) { w.game.Set(2, false); });
    stays("a lost hand", [](Wheel& w) {
        w.controllers[1].tracked = false;
        w.Frames(1);
    });
    g_case = "a late hand";
    {
        Wheel late;
        const auto packed = late.ladder.slot();
        late.Ask();
        late.game.clock += 700;
        late.Feel();
        late.Frames(3);
        Check(late.ladder.slot() == packed, "a request that nobody took in half a second is over");
    }
    g_case = "on the ground";
    Wheel gone;
    auto& loose = gone.game.Add(0x99, kNormal, {3, 3, 0});
    ds2::TakeFromWheel(GetTickCount64(), gone.game.player.at(), loose.info.at(), loose.id());
    gone.Frames(3);
    Check(!loose.slot(), "a piece that is not on him is not fetched");
}

}  // namespace

int main() {
    Carries();
    ComesBack();
    Refuses();
}
