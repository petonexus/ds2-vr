// The left hand at the left ear with Grip, from the controllers to the game's buttons. The game's own interface comes over the view for
// as long as it holds, and the game gets no button and no closed hand for it: a hold of its scanner's button that ends early is a scan.
#include "body_fixture.h"

#include <array>
#include <cmath>
#include <sstream>
#include <string>

namespace {

struct Rig {
    Game game;
    xr::BodyFeed body{game.Ask()};
    xr::ControllerFrame hands;
    core::Pose head{{}, {0, 1.7f, 0}};
    std::uint64_t now = 100;
    int buttons = 0;  // every button since the last Clear
    bool shown = false;

    Rig() {
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        Down();
        Right({.2f, -.5f, -.3f});
        std::string why;
        Check(body.Begin(now, 60000, why), "start in the world");
        for (int i = 0; i < 40; ++i) Step();
        Clear();
    }
    static core::Pose On(const core::Pose& head, core::Vec3 at) { return {head.orientation, head.position + core::Rotate(head.orientation, at)}; }
    void Left(core::Vec3 at) { left = at; }
    void Right(core::Vec3 at) { right = at; }
    void Ear() { Left({-.14f, -.04f, .07f}); }
    void Down() { Left({-.2f, -.6f, -.2f}); }
    void Clear() { buttons = 0; }
    void Step(unsigned ms = 11) {
        now += ms;
        hands.pose.left.grip = {lost_left == 0, lost_left == 0, On(head, left)};
        hands.pose.right.grip = {true, true, On(head, right)};
        auto frame = Frame(now);
        for (std::size_t eye = 0; eye < 2; ++eye) {
            const auto at = On(head, {eye == 0 ? -.03f : .03f, 0, 0});
            frame.views[eye].pose = {{at.orientation.x, at.orientation.y, at.orientation.z, at.orientation.w}, {at.position.x, at.position.y, at.position.z}};
        }
        body.Send(frame, hands, true);
        buttons |= Buttons(game);
        shown = body.shows_interface();
    }
    void For(unsigned total, unsigned ms = 11) { for (unsigned t = 0; t < total; t += ms) Step(ms); }

    core::Vec3 left, right;
    int lost_left = 0;
};

core::Quat About(core::Vec3 axis, float degrees) {
    const float half = degrees * 3.14159265f / 360, s = std::sin(half);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
}

// The left hand's grip in the last sample of the arms, or -1.
float Closed(const Game& game) {
    std::istringstream words(Sent(game, "arms"));
    std::string word;
    for (int count = 1; words >> word; ++count) {  // arms sample 7 <tick>, seven of the head, seven of the left hand, <index> <grip>
        if (count == 20) return std::stof(word);
    }
    return -1;
}

int LeftTrigger(const Game& game) {
    std::istringstream words(Sent(game, "pad xr"));
    std::string word;
    for (int count = 1; words >> word; ++count) {  // two after the word that has the buttons
        if (count == 11) return std::stoi(word);
    }
    return 0;
}

void ShowsWhileHeld() {
    const std::array heads{core::Pose{{}, {0, 1.7f, 0}}, core::Pose{About({0, 1, 0}, 80), {.2f, 1.7f, .1f}},
                           core::Pose{About({0, 0, 1}, 30), {0, 1.68f, 0}}, core::Pose{About({1, 0, 0}, -45), {0, 1.65f, 0}},
                           core::Pose{About({0, 1, 0}, -60), {0, 1.05f, 0}}};
    for (const auto& head : heads) {
        for (const unsigned ms : {8u, 11u, 33u}) {
            Rig rig;
            rig.head = head;
            rig.For(400, ms);
            rig.Clear();
            rig.Ear();
            rig.For(600, ms);
            Check(!rig.shown, "a hand that only rests at the ear shows nothing");
            for (int time = 0; time < 2; ++time) {
                rig.hands.input.left.squeeze = 1;
                rig.Step(ms);
                Check(rig.shown, "Grip shows the interface at once, wherever the head looks");
                rig.For(2500, ms);
                Check(rig.shown && Closed(rig.game) == 0, "it stays while he holds, and the game sees an open hand");
                rig.hands.input.left.squeeze = 0;
                rig.Step(ms);
                Check(!rig.shown, "an open hand ends it");
            }
            rig.hands.input.left.squeeze = 1;
            rig.For(100, ms);
            rig.Down();
            rig.Step(ms);
            Check(!rig.shown, "and so does a hand that leaves");
            rig.For(700, ms);
            Check(!rig.buttons && Closed(rig.game) == 0, "nothing was pressed or taken in the game, on the way down either");
            rig.hands.input.left.squeeze = 0;
            rig.For(50, ms);
            rig.hands.input.left.squeeze = 1;
            rig.For(50, ms);
            Check(!rig.shown && Closed(rig.game) > .9f, "the next squeeze down there is the game's again");
        }
    }
}

void Interruptions() {
    for (int kind = 0; kind < 3; ++kind) {
        Rig rig;
        rig.Ear();
        rig.hands.input.left.squeeze = 1;
        rig.For(300);
        Check(rig.shown, "it shows");
        if (kind == 0) rig.lost_left = 1;
        if (kind == 1) rig.body.Hold(true);        // the mod's panel
        if (kind == 2) rig.hands.focused = false;  // the headset's own menu
        rig.Step();
        Check(!rig.shown, "it goes at once with the hand, the panel or the headset's menu / " + std::to_string(kind));
        rig.lost_left = 0;
        rig.body.Hold(false);
        rig.hands.focused = true;
        rig.For(300);
        Check(rig.shown && !(rig.buttons & core::kScanButton), "and the way back shows it again / " + std::to_string(kind));
    }
}

// How far the last pad sample walks forward.
int Walk(const Game& game) {
    std::istringstream words(Sent(game, "pad xr"));
    std::string word;
    for (int i = 0; i < 7; ++i) words >> word;  // pad xr sample 5 <tick> <left x> <left y>
    return std::stoi(word);
}

// 42:58 of his test of 24 December: he pushed ahead with the hand at the ear, stopped, and had to push again.
void WalksOn() {
    Rig rig;
    rig.hands.input.left.stick_y = 1;
    rig.For(200);
    Check(Walk(rig.game) > 20000, "he walks");
    rig.Ear();
    for (const float squeeze : {0.f, 1.f, 0.f}) {
        rig.hands.input.left.squeeze = squeeze;
        for (int i = 0; i < 20; ++i) {
            rig.Step();
            Check(Walk(rig.game) > 20000 && !(rig.buttons & 0xF), "and goes on with the hand at the ear");
        }
    }
    rig.Down();
    for (int i = 0; i < 20; ++i) {
        rig.Step();
        Check(Walk(rig.game) > 20000, "and as it goes down");
    }
}

// The lower end of the ear's spot is the upper end of the strap's: one squeeze is not for both.
void LeavesTheStrap() {
    Rig rig;
    rig.game.firearm = R"(, "backpack": true, "hands": ["free", "free"])";
    rig.Left({-.14f, -.13f, .07f});
    rig.For(200);
    rig.hands.input.left.squeeze = 1;
    for (int i = 0; i < 20; ++i) {
        rig.Step();
        Check(rig.shown, "the interface shows, and stays while Grip is held / " + std::to_string(i));
    }
    for (int i = 0; i < 12; ++i) {
        rig.Left({-.14f, -.13f - .01f * i, .07f});
        rig.Step();
        Check(LeftTrigger(rig.game) == 0, "and the hand that goes down closed pulls no strap / " + std::to_string(i));
    }
}

void RightHandStillScans() {
    Rig rig;
    rig.Ear();
    rig.hands.input.left.squeeze = 1;
    rig.For(600);
    rig.Clear();
    rig.Right({.14f, -.04f, .07f});
    rig.For(60);
    Check(rig.buttons == core::kScanButton && rig.shown, "the right hand at its ear scans, with the interface open or not");
    rig.For(400);
    rig.Clear();
    rig.hands.input.right.stick_y = 1;
    rig.hands.input.left.stick_y = 1;
    rig.For(400);
    Check((rig.buttons & 0xF) == core::kPadUp && !(rig.buttons & core::kScanButton) && Walk(rig.game) > 20000 && rig.shown,
          "while it stays its stick presses the arrows, the left one walks and the interface stays");
}

}  // namespace

int main() {
    ShowsWhileHeld();
    Interruptions();
    WalksOn();
    LeavesTheStrap();
    RightHandStillScans();
}
