// A box that he throws strikes whoever it flies into, through the real src/ds2/hand_cargo.cpp and src/ds2/cargo_throw.cpp.
#include <string>

#include "cargo_game.h"

namespace {
using namespace cargo_game;

constexpr std::uint64_t kId = 16923682974734257;

struct Box {
    Session play;
    Piece& piece;
    double ms;
    int side;

    Box(int hand, double fps, double strikes) : piece(play.game.Add(kId, kNormal, {hand ? .3f : -.3f, .3f, 1.2f})), ms(1000 / fps), side(hand) {
        g_strikes = strikes;
        g_case = std::string(hand ? "right" : "left") + " hand, " + std::to_string(fps) + " frames a second";
        play.game.Set(2, true);  // SUBJECT_CAMERA
        Run(30);
        play.controllers[side].grip = 1;
        for (int i = 0; i < 12 && !piece.slot(); ++i) play.Frame(ms);
        Check(piece.slot() != 0, "the hand has the box");
        Run(100);
    }
    void Run(double how_long) { for (const auto end = play.game.clock + how_long; play.game.clock < end;) play.Frame(ms); }
    // The arm moves this way for a fifth of a second and opens on the way, or stands still and opens.
    void LetGo(Vec3 speed) {
        auto& controller = play.controllers[side];
        for (double done = 0; done < 200; done += ms) {
            controller.at = controller.at + speed * static_cast<float>(ms / 1000);
            play.Frame(ms);
        }
        controller.grip = 0;
        controller.at = controller.at + speed * static_cast<float>(ms / 1000);
        play.Frame(ms);
    }
    // Somebody a fifth of a second ahead on the way of the box, or as far beside it.
    void Meets(Vec3 beside = {}) {
        for (int i = 0; i < 12 && piece.velocity.y < 5; ++i) play.Frame(ms);
        Check(!piece.slot() && piece.velocity.y > 5, "the box flies");
        play.game.foe = piece.at() + piece.velocity * .2f + beside;
    }
    const std::string& log() const { return play.game.log; }
    bool Says(std::string_view what) const { return log().find(what) != std::string::npos; }
    std::size_t Lines() const {
        std::size_t count = 0;
        for (auto at = log().find("throw: "); at != std::string::npos; at = log().find("throw: ", at + 1)) ++count;
        return count;
    }
};

void Strikes() {
    for (const int side : {0, 1}) for (const double fps : {30., 45., 72., 120.}) {
        Box box(side, fps, 1);
        box.LetGo({0, 7, 1.5f});
        box.Meets();
        box.Run(1500);
        Check(box.play.game.struck == std::vector{kId} && box.play.game.throwers == std::vector{kThrower}, "the box strikes him once, as the player's throw: " + box.log());
        Check(box.Lines() == 1 && box.Says(side ? "throw: the right hand" : "throw: the left hand") && box.Says("struck somebody, after "), "and the log says so: " + box.log());
    }
}

void Misses() {
    Box box(1, 72, 1);
    box.LetGo({0, 7, 1.5f});
    box.Meets({2, 0, 0});
    box.Run(2500);
    Check(box.play.game.struck.empty() && box.Lines() == 1 && box.Says("struck nobody and came down, after "), "past him it strikes nobody: " + box.log());
    // The same box again, only put down.
    box.play.controllers[1].at = box.piece.at() + Vec3{0, 0, .1f};
    box.Run(100);
    box.play.controllers[1].grip = 1;
    for (int i = 0; i < 30 && !box.piece.slot(); ++i) box.play.Frame(box.ms);
    Check(box.piece.slot() != 0, "he takes it again");
    box.Run(200);
    box.play.controllers[1].grip = 0;
    box.play.game.foe = box.piece.at();
    box.Run(1500);
    Check(!box.piece.slot() && box.play.game.struck.empty() && box.Lines() == 1, "what a still hand puts down strikes nobody and is no throw: " + box.log());
}

void WithoutTheBlow() {
    for (const bool off : {true, false}) {
        Box box(1, 72, off ? 0 : 1);
        if (!off) Field<std::uint16_t>(box.play.game.blow.at(), 0x20) = 0x291;
        box.LetGo({0, 7, 1.5f});
        box.Meets();
        box.Run(2500);
        Check(!box.piece.slot() && box.play.game.struck.empty() && box.play.game.throwers.empty(), "it flies as before and strikes nobody");
        Check(box.Lines() == 1 && box.Says("came down, after ") && box.Says(off ? "by the switch" : "not as this build has it"), "and the log says why: " + box.log());
    }
}

}  // namespace

int main() {
    Strikes();
    Misses();
    WithoutTheBlow();
}
