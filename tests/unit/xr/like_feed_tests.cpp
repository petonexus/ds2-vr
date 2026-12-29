// A thumb up, from the controllers to the wish for a like (issue 157), beside a prompt that the same closing hand would press.
#include "body_fixture.h"
#include "core/ideas.h"

#include <array>
#include <cmath>
#include <string>

namespace {

struct Rig {
    Game game;
    bool offered = true;  // what the game's side answers
    int asked = 0, all = 0;
    std::array<int, 2> ticks{};
    xr::BodyFeed feed{[this](const std::string& request) {
        if (request.starts_with("fists")) return std::string(R"({"ok": true, "reach": false, "fighting": false, "touches": [0, 0]})");
        if (request == "like look") return std::string(offered ? R"({"ok": true, "offered": true})" : R"({"ok": true, "offered": false})");
        if (request == "like ask") return ++asked, std::string(offered ? R"({"ok": true, "taken": true})" : R"({"ok": true, "taken": false})");
        return game.Reply(request);
    }};
    xr::ControllerFrame hands;
    std::array<core::Vec3, 2> at{{{-.2f, 1, 0}, {.06f, 1.49f, -.40f}}};  // the head is at 1.7 m
    core::Quat turned = core::FromAxes({1, 0, 0}, {0, 0, 1}, {0, -1, 0});  // the thumb up
    std::uint64_t now = 100;

    Rig() {
        game.firearm = R"(, "hands": ["free", "free"], "bare": true)";
        hands.focused = true;
        hands.input.left = hands.input.right = {.active = true, .thumb_known = true};
        std::string why;
        Check(feed.Begin(now, 600000, why), "start in the world");
        For(600);
        ticks = {};
    }
    void Step() {
        now += 11;
        for (std::size_t side = 0; side < 2; ++side) (side ? hands.pose.right : hands.pose.left).grip = {true, true, {side ? turned : core::Quat{}, at[side]}};
        feed.Send(Frame(now), hands, true);
        all |= Buttons(game);
        const auto felt = feed.TakeTicks();
        ticks[0] += felt.left.amplitude > 0, ticks[1] += felt.right.amplitude > 0;
    }
    void For(unsigned total) {
        for (unsigned t = 11; t <= total; t += 11) Step();
    }
    void Close(float grip) { hands.input.right.squeeze = grip; }
};

}  // namespace

int main() {
    Rig p;
    p.For(500);
    Check(!p.asked, "an open hand asks for nothing");
    p.Close(1);
    p.For(200);
    Check(!p.asked, "nor does one that has only just closed");
    p.For(1500);
    Check(p.asked == 1 && p.ticks == std::array{0, 1}, "a thumb up asks once, and that hand alone feels it");
    Check(!p.all, "and no button is pressed");

    const auto raised = [](const Rig& rig) { return Sent(rig.game, "arms").find(" raised 2") != std::string::npos; };
    Check(raised(p), "the character's own thumb goes up with it, on that hand");
    Check(p.feed.liked() == 1, "and who counts the likes knows the hand");
    p.Close(0);
    p.For(50);
    Check(!raised(p), "an open hand has none");
    core::Ideas::Turn(core::Idea::ThumbUp, false);
    p.Close(1);
    p.For(600);
    Check(!raised(p), "turned off, the fingers follow the controller alone");
    core::Ideas::Turn(core::Idea::ThumbUp, true);

    Rig none;
    none.offered = false;
    none.Close(1);
    none.For(1500);
    Check(none.asked == 1 && none.ticks == std::array{0, 0} && !none.all, "without a like on offer nothing is felt, and nothing pressed");

    for (const bool offered : {true, false}) {
        Rig door;
        door.offered = offered;
        core::PromptList list;
        list.Add({.button = core::PromptButton::X, .hold = true, .ready = true});
        door.feed.SetPrompts(list);
        door.For(400);
        door.Close(1);
        door.For(600);
        Check(!(door.all & core::kPadX) == offered, "beside a like the closing hand presses no prompt, and without one it does");
    }

    // Beside a case of another player the game offers to take it all the while.
    for (const bool beside : {false, true}) {
        Rig box;
        box.game.firearm += R"(, "offered": [true, true])";
        if (beside) box.game.nearby = "[false, true]";
        box.For(300);
        box.Close(1);
        box.For(1500);
        Check(box.asked == !beside, "a thumb up beside a case is a like for it, and a hand that the game calls near one takes it");
    }

    Rig thumb;
    thumb.hands.input.right.thumb_touch = true;
    thumb.Close(1);
    thumb.For(1000);
    Check(!thumb.asked, "with the thumb on the controller it is no sign");

    Rig armed;
    armed.game.armed = true;
    armed.For(300);
    armed.Close(1);
    armed.For(1000);
    Check(!armed.asked, "a hand with a gun gives no like");
    std::puts("like feed: ok");
}
