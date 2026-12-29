// The care action from the controllers to the pad: both hands at the base of the pod, on the way the session sends them.
#include "body_fixture.h"

#include <array>
#include <cmath>
#include <numbers>
#include <string>

namespace {

struct Rig {
    Game game;
    std::string uses = R"("free", "free")", more = R"(, "backpack": true)";
    bool gives = true, cares = false;  // the game's side: whether it has something to offer, and whether the action runs
    std::uint64_t cared = 0;
    int asked = 0, left = 0;
    bool deaf = false;    // the game does not take its own button for the end
    bool silent = false;  // the arms say nothing of the player while the action runs
    xr::BodyFeed feed{[this](const std::string& request) {
        if (request.starts_with("care")) {
            asked += request == "care ask";
            if (request == "care leave" && cares) ++left, cares = false;
            return std::string(R"({"ok": true, "offered": )") + (gives && !cares && request == "care ask" ? "true" : "false") + R"(, "active": )" +
                   (cares ? "true" : "false") + R"(, "pace": 0.0, "least": 1.0, "most": 5.0})";
        }
        if (!request.starts_with("arms sample")) return game.Reply(request);
        game.requests.push_back(request);
        if (silent && cares) return std::string(R"({"ok": true, "near": [false, false]})");
        return R"({"ok": true, "near": [false, false], "weapon": )" + std::string(game.armed ? "true" : "false") +
               R"(, "aim": false, "vehicle": false)" + more + R"(, "hands": [)" + (cares ? R"("busy", "busy")" : uses) + "]}";
    }};
    xr::ControllerFrame c;
    const core::Vec3 head{0, 1.7f, 0};
    std::array<core::Pose, 2> grips{};
    std::uint64_t tick = 100;
    int all = 0;
    std::array<int, 2> pulled{};
    float travel = 0, stick = 0;

    Rig() {
        c.focused = true;
        c.input.left = c.input.right = {.active = true, .thumb_known = true};
        Both(.2f, -.7f, 0);
        std::string why;
        Check(feed.Begin(100, 600000, why), "take the pad for the care action");
        Run(600);
    }
    void Both(float out, float up, float ahead) {
        for (std::size_t side = 0; side < 2; ++side) grips[side] = {{}, head + core::Vec3{side ? out : -out, up, -ahead}};
    }
    void Close(float squeeze) { c.input.left.squeeze = c.input.right.squeeze = squeeze; }
    void Clear() { all = 0, pulled = {}, travel = 0; }
    void Frame1() {
        game.requests.clear();
        auto frame = Frame(tick += 11);
        for (std::size_t eye = 0; eye < 2; ++eye) frame.views[eye].pose = {{0, 0, 0, 1}, {eye ? .03f : -.03f, head.y, head.z}};
        for (std::size_t side = 0; side < 2; ++side) (side ? c.pose.right : c.pose.left).grip = {true, true, grips[side]};
        feed.Send(frame, c);
        const int buttons = Buttons(game);
        all |= buttons;
        const auto triggers = Triggers(game);
        pulled = {std::max(pulled[0], triggers.first), std::max(pulled[1], triggers.second)};
        std::istringstream words(Sent(game, "pad xr"));
        std::string word;
        for (int count = 1; words >> word; ++count) {
            if (count != 7) continue;
            const float now = static_cast<float>(std::stoi(word)) / 32767;
            travel += std::abs(now - stick);
            stick = now;
        }
        cared = cares ? cared + 11 : 0;
        if (buttons & core::kPadDown) cares = gives;
        if ((buttons & core::kPadX) && cared > 2000 && !deaf) cares = false;
    }
    void Run(unsigned ms) { for (unsigned t = 0; t < ms; t += 11) Frame1(); }
    void Take() {
        Both(.08f, -.70f, .20f);
        Close(0);
        Run(300);
        Clear();
        Close(1);
    }
    void Rock(float reach, unsigned ms) {
        for (unsigned t = 0; t < ms; t += 11) {
            Both(.08f, -.70f + reach * std::sin(2 * std::numbers::pi_v<float> * .8f * static_cast<float>(t) / 1000), .20f);
            Frame1();
        }
    }
};

void Whole() {
    Rig p;
    Check(!p.asked && !(p.all & core::kPadDown), "arms that hang ask the game for nothing");
    p.Take();
    p.Run(500);
    Check(p.asked && !p.cares && !p.all && !p.pulled[0] && !p.pulled[1], "both hands at the base of the pod pull no strap and press nothing yet");
    p.Run(500);
    Check(p.cares && p.all == core::kPadDown, "held for a while, they press the game's own button for it, and only that");
    p.Clear();
    p.Run(1500);
    Check(!p.all && !p.pulled[0] && !p.pulled[1] && p.travel < .02f, "still hands rock nothing");
    p.Rock(.05f, 1250);
    p.Clear();
    p.Rock(.05f, 5000);
    Check(p.travel > 1.15f * 5 && p.travel < 4.6f * 5, "hands that rock move the stick as fast as the game calls good");
    Check(!p.all && !p.pulled[0] && !p.pulled[1] && p.cares, "and nothing else");
    p.Close(0);
    p.Run(700);
    Check(!p.cares && p.all == core::kPadX, "both hands open and the game's own button ends it");
    p.Clear();
    p.asked = 0;
    p.Run(1000);
    Check(!p.all && !p.asked && !p.stick, "and nothing goes on after it");
}

void Straps() {
    Rig p;
    p.Both(.2f, -.45f, .18f);
    p.Run(200);
    p.Clear();
    p.Close(1);
    p.Run(1500);
    Check(!p.asked && p.pulled[0] == 255 && p.pulled[1] == 255, "both straps at the shoulders stay the straps");
    p.Both(.08f, -.70f, .20f);
    p.Run(1500);
    Check(!p.asked && !p.cares, "also when the closed hands come down to the belly");
    p.Close(0);
    p.Run(200);
    p.gives = false;
    p.Take();
    p.Run(1000);
    Check(!p.pulled[0] && !(p.all & core::kPadDown), "without an offer the button is not pressed");
    p.Run(1500);
    Check(p.pulled[0] == 255 && p.pulled[1] == 255, "and after a while the hands hold the straps, as ever");
}

void NotNow() {
    const auto nothing = [](const char* why, auto change) {
        Rig p;
        change(p);
        p.Run(300);
        p.Take();
        p.Run(2500);
        Check(!p.asked && !p.cares && !(p.all & core::kPadDown), why);
    };
    nothing("a gun in the hands is no care", [](Rig& p) { p.game.armed = true; });
    nothing("nor is a piece of cargo", [](Rig& p) { p.uses = R"("cargo", "free")"; });
    nothing("nor somebody who falls", [](Rig& p) { p.more = R"(, "backpack": true, "unstable": true, "correction": "right")"; });
    nothing("nor somebody who walks", [](Rig& p) { p.c.input.left.stick_y = 1; });
}

// A menu in the middle of it: the hands find the action again, and one that they never held goes on.
void Again() {
    Rig p;
    p.Take();
    p.Run(1500);
    Check(p.cares, "it runs");
    p.c.input.left.menu = true;
    p.Run(100);
    p.c.input.left.menu = false;
    p.Run(100);
    p.Clear();
    p.Rock(.05f, 3000);
    Check(p.travel > 2 && !p.pulled[0], "after a menu the same hands rock on");
    p.Close(0);
    p.Run(700);
    Check(!p.cares, "and can end it");
    Rig open;
    open.Take();
    open.Run(1500);
    open.c.input.left.menu = true;
    open.Run(1500);
    open.Close(0);
    open.Run(100);
    open.c.input.left.menu = false;
    open.Run(1000);
    Check(!open.cares, "hands that opened in the menu end it after the menu");
    Rig other;
    other.cares = true;
    other.Run(3000);
    Check(other.cares && !(other.all & core::kPadX), "an action that something else began is not ended by hands that never held it");
}

// The model of the arms is not the walk's while the action runs, so nothing may be known of the player from it.
void Silent() {
    Rig p;
    p.silent = true;
    p.Take();
    p.Run(1500);
    Check(p.cares, "it begins");
    p.Rock(.05f, 1500);
    p.Clear();
    p.Rock(.05f, 5000);
    Check(p.travel > 1.15f * 5 && !p.pulled[0] && !p.pulled[1], "the hands rock on without a word from the arms");
    p.Close(0);
    p.Run(700);
    Check(!p.cares, "and end it");
}

// The game cuts the action as he loses his balance: the hands that still squeeze hold both straps at once.
void Cut() {
    Rig p;
    p.Take();
    p.Run(1500);
    p.cares = p.gives = false;
    p.more = R"(, "backpack": true, "unstable": true, "correction": "right")";
    p.Clear();
    p.Run(60);
    Check(p.pulled[0] == 255 && p.pulled[1] == 255, "somebody who falls has his straps, also with the hands that held the pod");
    Rig walks;
    walks.Both(.08f, -.70f, .20f);
    walks.Run(200);
    walks.c.input.left.stick_y = 1;
    walks.Run(50);
    walks.Close(1);
    walks.Run(2000);
    walks.c.input.left.stick_y = 0;
    walks.Clear();
    walks.Run(2500);
    Check(!walks.asked && !walks.cares && walks.pulled[0] == 255, "fists of a walk hold the straps when he stops");
    Rig low;
    low.game.crouched = true;
    low.Run(300);
    low.Take();
    low.Run(2500);
    Check(!low.asked, "somebody who crouches begins nothing");
}

}  // namespace

// A game that does not take its own button: the player is not kept in the action.
void Stuck() {
    Rig p;
    p.deaf = true;
    p.Take();
    p.Run(20000);
    Check(p.cares && !p.left, "hands that hold leave nothing, however long");
    p.Close(0);
    p.Clear();
    p.Run(10000);
    Check(p.cares && !p.left && (p.all & core::kPadX), "the game's own button comes first");
    p.Run(8000);
    Check(p.left == 1 && !p.cares, "then the action is ended without it");
}

int main() {
    Stuck();
    Cut();
    Silent();
    Whole();
    Straps();
    NotNow();
    Again();
    std::puts("body care: ok");
}
