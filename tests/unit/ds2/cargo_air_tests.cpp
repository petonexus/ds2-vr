// Issue 141 through the real src/ds2/hand_cargo.cpp and src/ds2/air_catch.cpp: a box that he tosses is caught by the hand that closes on it.
#include <string>

#include "cargo_game.h"

namespace {
using namespace cargo_game;

constexpr std::uint64_t kId = 16923682974734257;

bool Has(std::string_view what) { return ds2::HandCargoReport().find(what) != std::string::npos; }

// One hand with a box in it. The game's list of loose pieces stays empty after that: in three of six recorded throws it did not have
// the piece in the air, and nothing here may lean on it.
struct Toss {
    Session play;
    Piece& piece;
    double ms;
    int side;

    Toss(int hand, double fps, double on) : piece(play.game.Add(kId, kNormal, {hand ? .3f : -.3f, .3f, 1.2f})), ms(1000 / fps), side(hand) {
        g_catch = on;
        g_case = std::string(hand ? "right" : "left") + " hand, " + std::to_string(fps) + " frames a second";
        play.game.Set(2, true);  // SUBJECT_CAMERA
        Run(30);
        play.controllers[side].grip = 1;
        for (int i = 0; i < 12 && !piece.slot(); ++i) play.Frame(ms);
        Check(In(side), "the hand has the box");
        Field<std::int32_t>(play.game.pad.at(), 0x12D98) = 0;
        Run(100);
        ds2::TakeCargoFeel();
    }
    void Run(double how_long) { for (const auto end = play.game.clock + how_long; play.game.clock < end;) play.Frame(ms); }
    void Until(double after_ms) { while (play.game.clock < piece.freed_at + after_ms) play.Frame(ms); }
    bool In(int hand) const { return piece.slot() == play.game.hands[hand].slot; }
    // The arm moves this way for a fifth of a second, and opens on the way.
    void Throw(Vec3 speed) {
        auto& controller = play.controllers[side];
        for (double done = 0; done < 200; done += ms) {
            controller.at = controller.at + speed * static_cast<float>(ms / 1000);
            play.Frame(ms);
        }
        controller.grip = 0;
        controller.at = controller.at + speed * static_cast<float>(ms / 1000);
        play.Frame(ms);
        for (int i = 0; i < 6 && piece.slot(); ++i) play.Frame(ms);
        Check(!piece.slot(), "the box has left the hand");
    }
    bool Waits(int hand) const {  // what keeps the door, the breath, the strap and the fist off this closing
        const auto sample = ds2::UpdateCargoSample(GetTickCount64(), {});
        return sample.close[hand] && sample.reserved[hand];
    }
};

constexpr double kRates[]{45, 72, 120};

void UpAndDown() {
    for (const int side : {0, 1}) for (const double fps : kRates) {
        Toss toss(side, fps, 1);
        toss.Throw({0, 0, 2.5f});
        toss.Until(200);
        Check(!toss.piece.slot() && Has("\"caught\": 0"), "it goes up");
        toss.Until(430);
        Check(toss.Waits(side), "the hand under it waits for it");
        toss.play.controllers[side].grip = 1;
        toss.Run(120);
        Check(toss.In(side), "the closing hand has it: " + ds2::HandCargoReport());
        Check(ds2::TakeCargoFeel()[side] == ds2::CargoFeel::Taken && Has("\"caught\": 1") && Has("\"caught_by\": " + std::to_string(side)), "and feels it");
        toss.Run(600);
        Check(toss.In(side), "and keeps it while it is closed");
        toss.play.controllers[side].grip = 0;
        toss.Run(800);
        Check(!toss.piece.slot(), "and lets it go when it opens");
    }
}

void HandToHand() {
    for (const int side : {0, 1}) for (const double fps : kRates) {
        Toss toss(side, fps, 1);
        const int other = 1 - side;
        const float way = side ? -1.f : 1.f;
        toss.play.controllers[other].at = toss.play.controllers[side].at + Vec3{way * .9f, 0, .3f};
        toss.Run(50);
        toss.Throw({way * 2, 0, 1});
        toss.Until(130);
        toss.play.controllers[other].grip = 1;
        toss.Run(150);
        Check(toss.In(other) && Has("\"caught\": 1"), "the other hand has it: " + ds2::HandCargoReport());
    }
}

void AMissFallsAsEver() {
    {
        Toss toss(1, 72, 1);
        toss.Throw({0, 0, 2.5f});
        toss.Run(1500);
        Check(!toss.piece.slot() && toss.piece.at().z < .2f, "an open hand catches nothing");
        toss.play.controllers[1].at = toss.piece.at() + Vec3{0, 0, .2f};
        toss.Run(50);
        Check(!toss.Waits(1), "and one beside a box that lies there does not wait for it");
        toss.play.controllers[1].grip = 1;
        toss.Run(100);
        Check(!toss.piece.slot() && Has("\"caught\": 0"), "nor is that a catch");
    }
    {
        Toss toss(1, 72, 1);
        toss.Throw({0, 3, 1.5f});
        toss.play.controllers[1].grip = 1;  // the fist closes behind the throw
        toss.Run(1200);
        Check(!toss.piece.slot(), "a throw is not pulled back");
    }
    {
        Toss toss(1, 72, 1);
        toss.Throw({0, 0, 2.5f});
        toss.Until(430);
        Field<std::uint8_t>(toss.piece.info.at(), 0x83) = 3;
        toss.play.controllers[1].grip = 1;
        toss.Run(200);
        Check(!toss.piece.slot() && Has("a state that no hand takes"), "nor is one that no hand of the game would take");
    }
    {
        Toss toss(1, 72, 1);
        toss.Throw({0, 0, 2.5f});
        toss.Until(430);
        toss.play.game.fits = [](std::uint8_t) { return false; };
        toss.play.controllers[1].grip = 1;
        toss.Run(200);
        Check(!toss.piece.slot() && Has("\"caught\": 0") && Has("it does not fit the hand"), "nor one that does not fit");
    }
}

void WithoutTheSwitch() {
    float speeds[2]{};
    for (const int on : {0, 1}) {
        Toss toss(1, 72, on);
        toss.Throw({0, 0, 3.5f});
        toss.Until(200);
        speeds[on] = toss.piece.velocity.z;
        if (on) continue;
        Check(!toss.Waits(1), "no hand waits for anything");
        toss.play.controllers[1].at = toss.piece.at() + Vec3{0, 0, -.3f};
        toss.Until(900);
        toss.play.controllers[1].at = toss.piece.at() + Vec3{0, 0, -.2f};
        toss.play.controllers[1].grip = 1;
        toss.Run(100);
        Check(!toss.piece.slot() && Has("\"caught\": 0"), "and nothing is caught");
        Check(Has("\"seen\": [{") && Has("\"id\": \"" + std::to_string(kId) + "\""), "but the report has followed it");
    }
    Check(speeds[0] - speeds[1] > .8f, "a steep toss has the hand's own speed only with it: " + std::to_string(speeds[0]) + " and " + std::to_string(speeds[1]));
}

}  // namespace

int main() {
    UpAndDown();
    HandToHand();
    AMissFallsAsEver();
    WithoutTheSwitch();
}
