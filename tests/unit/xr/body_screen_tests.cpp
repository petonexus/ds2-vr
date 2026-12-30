// The watch beside a menu on the flat screen, through the pad that the game gets (#137).
#include "body_fixture.h"

#include <cmath>

#include "core/wrist.h"

namespace {

struct Rig {
    Game game;
    xr::BodyFeed feed{game.Ask()};
    xr::ControllerFrame c;
    core::Vec3 head{0, 1.7f, 0}, watch;
    std::uint64_t tick = 100;
    float pitch = -std::atan2(.35f, .30f);
    core::MenuStick menu = core::MenuStick::List;
    bool flat = true, held = false;
    int presses = 0, others = 0, pulses = 0;

    Rig() {
        c.focused = true;
        c.input.left = c.input.right = {.active = true, .thumb_known = true};
        const auto to_eyes = core::Vec3{0, .35f, .30f} * (1 / core::Length({0, .35f, .30f}));
        const core::Vec3 x = to_eyes * -1, y{-1, 0, 0};
        const core::Pose left{core::FromAxes(x, y, core::Cross(x, y)), head + core::Vec3{.03f, -.35f, -.30f}};
        c.pose.left.grip = {true, true, left};
        watch = core::WristPanel(left).position;
        Finger(.3f);
        std::string why;
        Check(feed.Begin(100, 600000, why), "take the pad beside the flat screen");
    }
    void Finger(float gap) { c.pose.right.grip = {true, true, {{}, watch + core::Vec3{gap, .10f, .03f}}}; }
    void Run(unsigned ms) {
        for (unsigned t = 0; t < ms; t += 11) {
            game.requests.clear();
            auto frame = Frame(tick += 11);
            for (std::size_t eye = 0; eye < 2; ++eye)
                frame.views[eye].pose = {{std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)}, {head.x + (eye ? .03f : -.03f), head.y, head.z}};
            feed.SetFlatScreen(flat);
            if (t % 55 == 0) feed.OnMenu(menu);  // as often as the session tells it
            feed.Send(frame, c);
            const int buttons = Buttons(game);
            presses += (buttons & core::kPadBack) && !held;
            held = buttons & core::kPadBack;
            others |= buttons & ~core::kPadBack;
            pulses += feed.TakeTicks().right.amplitude > 0;
        }
    }
    // What a whole touch gives with something else going on.
    int Touch() {
        Finger(.3f);
        Run(500);
        presses = others = pulses = 0;
        Finger(.02f);
        Run(700);
        const int told = presses;
        Finger(.3f);
        Run(300);
        return told;
    }
};

void WatchAcrossPages() {
    for (unsigned duration : {66u, 165u}) for (bool changing : {false, true}) {
        Rig watch;
        watch.menu = core::MenuStick::TerminalMap;
        watch.Run(500);
        watch.Finger(.02f);
        watch.Run(duration);
        const auto count = watch.presses;
        Check(count == (duration >= 100), "the old page only gets a completed contact");
        if (changing) {
            watch.menu = core::MenuStick::Changing;
            watch.Run(220);
        }
        watch.menu = core::MenuStick::List;
        watch.Run(11);
        Check(!watch.held, "the next page never receives the tail of a View press");
        watch.Run(400);
        Check(watch.presses == count && !watch.others, "a contact cannot finish on a different page");
        Check(watch.Touch() == 1, "a new contact on the new page still works");
    }
    Rig r;
    r.menu = core::MenuStick::TerminalMap;
    r.Run(500);
    r.Finger(.02f);
    r.Run(165);
    Check(r.held && r.presses == 1, "the map receives View while the finger rests on the watch");
    r.feed.Hold(true);
    r.Run(11);
    Check(!r.held, "opening the VR panel cuts the unfinished View press");
    r.menu = core::MenuStick::List;
    r.feed.Hold(false);
    r.Run(600);
    Check(r.presses == 1 && !r.others, "the same contact cannot open list information after the panel closes");
    Check(r.Touch() == 1 && !r.others, "a new touch opens list information once");
}

}  // namespace

int main() {
    WatchAcrossPages();
    Rig p;
    Check(p.Touch() == 1 && p.pulses == 1, "a finger on the watch presses View once in a menu, and he feels it");
    Check(!p.others, "and nothing else: never Start");
    Check(!p.feed.TakeMenuTouch(), "nor does it ask for the game's menu");
    Check(p.Touch() == 1, "the next touch does it again");

    Rig scene;  // no menu, and the game keeps the camera
    scene.menu = core::MenuStick::Analog;
    scene.game.refused = "head";
    Check(scene.Touch() == 1 && !scene.feed.head_taken(), "in a scene too, for the like");
    Rig world;  // the picture of a menu may stand there for a moment after the world came back
    world.menu = core::MenuStick::Analog;
    world.Run(700);
    Check(world.feed.head_taken() && !world.feed.hears_screen(), "then he is in the world");
    Check(!world.Touch(), "where the touch asks for the game's menu and presses nothing here: Menu in body_moves_tests.cpp");

    const auto quiet = [&](const char* why, auto change, auto back) {
        change();
        Check(!p.Touch(), why);
        back();
    };
    auto &left = p.c.input.left, &right = p.c.input.right;
    quiet("a closed left grip", [&] { left.squeeze = 1; }, [&] { left.squeeze = 0; });
    quiet("a closed right grip", [&] { right.squeeze = 1; }, [&] { right.squeeze = 0; });
    quiet("a left trigger", [&] { left.trigger = 1; }, [&] { left.trigger = 0; });
    quiet("a right trigger", [&] { right.trigger = 1; }, [&] { right.trigger = 0; });
    quiet("the left stick pushed", [&] { left.stick_x = 1; }, [&] { left.stick_x = 0; });
    quiet("the wheel open", [&] { p.feed.SetWheel(true, 0); }, [&] { p.feed.SetWheel(false, 0); });
    quiet("no focus", [&] { p.c.focused = false; }, [&] { p.c.focused = true; });
    quiet("both eyes shown", [&] { p.flat = false; }, [&] { p.flat = true; });
    quiet("eyes elsewhere, the controllers in his lap", [&] { p.pitch = 0; }, [&] { p.pitch = -std::atan2(.35f, .30f); });
    Check(p.Touch() == 1, "and it still works after all of that");
    p.feed.End();
    Check(!p.feed.hears_screen(), "the end of the session forgets the flat screen");
    std::puts("body screen: ok");
}
