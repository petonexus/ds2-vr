// Exercise the same input, tracking and head packets as a live session.
#include "body_fixture.h"

#include <cmath>

namespace {

struct Rig {
    Game game;
    xr::BodyFeed feed{game.Ask()};
    xr::ControllerFrame hands;
    std::uint64_t now = 1000;
    XrTime display = 0, period = 0;  // the headset's clock for the frame: zero is not known

    Rig() {
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        hands.pose.left.grip = hands.pose.right.grip = {true, true, {{}, {0, 1.2f, -.5f}}};
        std::string why;
        Check(feed.Begin(now, 10000, why, true), "start");
        feed.SetTurn(45, 90);
        for (int i = 0; i < 14; ++i) Step(0, 0, 50);
        Check(feed.head_taken(), "the head is in the world");
    }

    void Step(float x, float y = 0, std::uint64_t ms = 10, bool allow = true) {
        hands.input.right.stick_x = x;
        hands.input.right.stick_y = y;
        auto frame = Frame(now += ms);
        frame.display_time = display ? display += period : 0;
        feed.Send(frame, hands, allow);
    }

    // The first frames with a headset clock: the one before has none to measure from.
    void Clocked(XrTime step_ns) {
        display = 9'000'000'000;
        period = step_ns;
        Step(0);
        Step(0);
    }

    float Heading() const {
        const auto sent = Sent(game, "head");
        std::istringstream words(sent);
        std::string token;
        for (int i = 0; i < 12; ++i) Check(bool(words >> token), "expected a full head packet, got " + sent);
        float degrees = 0;
        return words >> degrees ? degrees : 0;
    }

    void Expect(float degrees, std::string_view why) const {
        Check(std::abs(Heading() - degrees) < .0001f, std::string(why) + " / " + Sent(game, "head"));
    }
};

void Rates() {
    for (const unsigned hz : {45u, 90u}) {
        Rig r;
        r.Step(1, 0, 5);
        r.Expect(.45f, "the fractional right turn reaches the engine");
        r.Step(1, 0, 0);
        r.Expect(.45f, "a repeated tick applies no extra turn");
        for (unsigned i = 1; i <= hz; ++i) r.Step(-1, 0, i * 1000 / hz - (i - 1) * 1000 / hz);
        r.Expect(-89.55f, "one real second of uneven ticks gives the selected speed");
        Check(Sent(r.game, "pad xr").ends_with(" 0 0 0 0"), "the native camera gets no second turn");
        r.Step(0);
        r.Step(1, 0, 500);
        r.Step(1);
        r.Expect(-89.55f, "no catch-up turn after a stall");
    }
}

// The tick of the game moves in steps of 16 ms, so at 90 Hz one frame sees none of them and the next two: a steady stick turned in
// uneven steps. The clock that the headset gives each frame is even.
void HeadsetClock() {
    Rig r;
    r.Clocked(11'111'111);
    float last = r.Heading();
    for (const auto ms : {0, 15, 16, 0, 16, 15, 16, 0, 0, 31}) {
        r.Step(1, 0, ms);
        Check(std::abs(r.Heading() - last - 1.f) < .0001f, "each frame at 90 Hz turns the same, whatever the tick says");
        last = r.Heading();
    }
    r.Step(1, 0, 130);
    Check(std::abs(r.Heading() - last - 1.f) < .0001f, "the headset's clock alone decides: a long tick step with a short display step still turns");
    last = r.Heading();
    r.period = 100'000'000;
    r.Step(1, 0, 16);
    Check(std::abs(r.Heading() - last - 9.f) < .0001f, "a display step of exactly 100 ms is still one step");
    last = r.Heading();
    r.period = 11'111'111;
    r.now -= 1000;
    r.Step(1, 0, 10);
    r.Expect(last, "a tick that goes back breaks the turn although the headset's clock went on");
    r.Step(0, 0, 10);
    r.Step(1, 0, 10);
    r.Expect(last + 1, "and a fresh push turns again");
    last = r.Heading();
    r.period = 0;  // the same display time again: nothing has passed on the headset
    r.Step(1, 0, 16);
    r.Expect(last, "a repeated display time applies no extra turn");
    r.period = 11'111'111;
    r.Step(1, 0, 16);
    r.Expect(last + 1, "and the next one goes on from there");
    r.display = 0;  // a frame with no display time takes the tick
    r.Step(1, 0, 16);
    r.Expect(last + 1 + 1.44f, "a missing display time falls back to the tick");
    r.Step(1, 0, 16);
    r.Expect(last + 1 + 2.88f, "and goes on with the tick until two frames have one");
    r.display = 9'000'000'000;
    r.Step(1, 0, 16);
    r.Step(1, 0, 15);
    r.Expect(last + 1 + 2.88f + 1.44f + 1.f, "the headset's clock takes over again");
    for (const XrTime jump : {-50'000'000, 500'000'000}) {
        const auto held = r.Heading();
        r.display += jump;
        r.Step(1, 0, 16);
        r.period = 11'111'111;
        r.Step(1, 0, 16);
        r.Expect(held, jump < 0 ? "a clock that goes back breaks the turn" : "a stall is not caught up");
        r.Step(0, 0, 16);
        r.Step(1, 0, 16);
        r.Expect(held + 1, "and a fresh push turns again");
    }
}

void Interruptions() {
    for (int interruption = 0; interruption < 11; ++interruption) {
        Rig r;
        r.Step(1);
        auto& right = r.hands.input.right;
        auto& grip = r.hands.pose.right.grip;
        const auto original = r.hands;
        switch (interruption) {
        case 0: r.feed.Hold(true); break;
        case 1: r.hands.focused = false; break;
        case 2: grip.tracked = false; break;
        case 3: right.active = false; break;
        case 4: right.stick_inactive = true; break;
        case 5: r.feed.OnMenu(core::MenuStick::TerminalMap); break;
        case 6: r.feed.OnMenu(core::MenuStick::List); break;
        case 7: r.hands.input.left.menu = true; break;
        case 8: r.feed.Return(r.now); break;
        case 9: grip.pose.position = {.14f, 1.66f, .07f}; break;
        case 10: break;  // game menu, flat screen or equipment wheel owns the controls
        }
        r.Step(interruption == 4 ? 0.f : 1.f, 0, 10, interruption != 10);
        r.hands = original;
        r.feed.Hold(false);
        r.feed.OnMenu(core::MenuStick::Analog);
        for (int i = 0; i < 20; ++i) r.Step(1);
        r.Expect(.9f, "a held stick stays blocked after interruption " + std::to_string(interruption));
        r.Step(0);
        r.Step(-1);
        r.Expect(0, "a fresh push works after interruption " + std::to_string(interruption));
    }
}

void VerticalAndClick() {
    Rig r;
    r.Step(.55f, -.82f);
    Check(Buttons(r.game) & core::kPadRightShoulder, "a downward push still crouches");
    r.Step(.8f);
    r.Expect(0, "a diagonal crouch and its release cannot spin the camera");
    r.Step(0);
    r.hands.input.right.stick_click = true;
    r.Step(.7f);
    Check(Buttons(r.game) & core::kPadA, "a click still jumps");
    r.hands.input.right.stick_click = false;
    r.Step(.7f);
    r.Expect(0, "a click waits for neutral before turning");
    r.Step(0);
    r.Step(1);
    r.Expect(.9f, "one new push works again");
}

}  // namespace

int main() {
    Rates();
    HeadsetClock();
    Interruptions();
    VerticalAndClick();
}
