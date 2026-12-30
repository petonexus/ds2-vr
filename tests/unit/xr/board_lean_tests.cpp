// From a tracked pose through BodyFeed to the pad request the game receives.
#include "body_fixture.h"

#include <numbers>

namespace {

struct Rider {
    Game game;
    xr::BodyFeed feed{game.Ask()};
    xr::ControllerFrame hands;
    std::uint64_t tick = 1000;
    std::uint64_t display = 1000, epoch = 1;
    unsigned step = 11;
    float height = 1.7f, origin = 0, arm_height = -.7f;
    bool tracked = true, turn = true, duplicate = false;
    std::optional<core::RecenterRequest> recenter;

    Rider() {
        game.first_person = true;
        game.vehicle = true;
        game.firearm = R"(, "board": true)";
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        std::string why;
        Check(feed.Begin(tick, 60000, why, true), "start on the board");
        feed.OnMenu(core::MenuStick::Analog);
    }

    core::PadStick Send(float x, float roll, float y = 0, float yaw = 0) {
        if (!duplicate) tick += step;
        display += step;
        game.requests.clear();
        auto frame = Frame(tick);
        frame.display_time = static_cast<XrTime>(display * 1'000'000);
        frame.view_serial = display;
        frame.reference_epoch = epoch;
        if (!tracked) frame.view_flags = 0;
        constexpr float half = -std::numbers::pi_v<float> / 360;
        const auto q = core::Multiply({0, std::sin(half * yaw), 0, std::cos(half * yaw)},
                                      {0, 0, std::sin(half * roll), std::cos(half * roll)});
        for (auto& view : frame.views) {
            auto& pose = view.pose;
            const auto eye = core::Rotate(q, {pose.position.x, 0, 0});
            pose.orientation = {q.x, q.y, q.z, q.w};
            pose.position = {origin + x + eye.x, height + y + eye.y, eye.z};
        }
        hands.pose.left.grip = {true, true, {{}, {-.3f, height + y + arm_height, -.2f}}};
        hands.pose.right.grip = {true, true, {{}, {.3f, height + y + arm_height, -.2f}}};
        if (const auto result = feed.Calibrate(frame, hands, core::CalibrationPosture::Board, recenter)) {
            Check(recenter && result->applied, "recenter on a tracked board");
            recenter.reset();
        }
        feed.Send(frame, hands, turn);
        std::istringstream words(Sent(game, "pad xr"));
        std::string word;
        for (int i = 0; i < 5; ++i) words >> word;
        core::PadStick stick;
        Check(bool(words >> stick.x >> stick.y), "read the physical or virtual steering");
        return stick;
    }

    int Hold(float x = 0, float roll = 0, unsigned ms = 500) {
        int last = 0;
        for (unsigned t = 0; t < ms; t += step) last = Send(x, roll).x;
        return last;
    }
    void Ready() {
        feed.SetBoardLean(true);
        Check(!Hold(), "start straight");
    }
};

void LeavingList() {
    Rider r;
    r.Ready();
    r.feed.OnMenu(core::MenuStick::List);
    r.hands.input.left.stick_x = -.8f;
    r.Send(0, 0);
    r.feed.OnMenu(core::MenuStick::Analog);
    r.Hold();
    Check(!r.Hold(.14f, 11), "a held list direction prevents a lean even when the menu masks the stick");
    r.hands.input.left.stick_x = 0;
    Check(!r.Hold(.14f, 11), "the rider still needs to straighten up");
    r.Hold();
    Check(r.Hold(.14f, 11) > 0, "lean steering returns after both recenter");
}

void Turn() {
    Rider off;
    off.Hold();
    Check(!off.Hold(.2f, 12), "opt in before steering by leaning");
    for (const float height : {1.15f, 1.7f}) for (const unsigned step : {7u, 11u, 14u, 22u, 33u}) {
        Rider r;
        r.height = height;
        r.step = step;
        r.Ready();
        const auto shallow = r.Hold(.06f, 8);
        Check(shallow > 0 && r.Hold(.06f, 16) == shallow, "banking farther during a shallow turn keeps it steady");
        Check(!r.Hold(.049f, 16), "the centre dead zone still stops a banked turn");
        const auto gentle = r.Hold(.08f, 8);
        Check(gentle > 9100 && gentle < 17000, "a small lean clears the pad dead zone gently");
        const auto bend = r.Hold(.13f, 12);
        Check(gentle < bend && bend < 29000 && r.Hold(.23f, 16) == 32767, "turn progressively, up to full lock");
        Check(!r.Send(0, 0).x, "stop immediately at the centre");
        Check(std::abs(r.Hold(-.08f, -8) + gentle) < 5, "equal left and right turns");
        r.feed.SetBoardLean(false);
        Check(!r.Send(-.08f, -8).x, "switching off also stops a turn");
    }
}

void Takeover() {
    Rider r;
    auto& thumb = r.hands.input.left;
    r.feed.SetBoardLean(true);
    thumb.stick_x = .5f;
    Check(r.Hold() == 16384, "the thumb is already pushing when the ride begins");
    thumb.stick_x = 0;
    Check(!r.Hold(.14f, 10), "letting go during a lean cannot teach the starting posture");
    r.Ready();
    Check(r.Hold(.14f, 10) > 0, "the rider has settled now");
    thumb.stick_x = -.125f;
    thumb.stick_y = .5f;
    Check(r.Send(.14f, 10) == core::PadStick{-4096, 16384}, "both axes of a correction go straight through");
    thumb.stick_x = thumb.stick_y = 0;
    Check(!r.Hold(.14f, 10), "no turn on release until the rider straightens up");
    r.Hold();
    Check(r.Hold(.14f, 10) > 0, "lean after the correction");
    r.duplicate = r.game.silent = true;
    thumb.stick_x = -.125f;
    Check(r.Send(.14f, 10).x == -4096, "even a small correction between game ticks takes over");
    thumb.stick_x = 0;
    r.duplicate = r.game.silent = false;
    Check(!r.Hold(.14f, 10), "the following tick must not restore the old lean");
}

void LookAndJump() {
    Rider r;
    r.Ready();
    for (const int side : {-1, 1}) {
        Check(!r.Hold(.16f * side, 0), "stepping sideways alone cannot turn");
        Check(!r.Hold(0, 12.f * side), "nor can rolling the head in place");
        Check(!r.Hold(.16f * side, -12.f * side), "a tilt against the movement cannot turn");
        // Rolling the headset around a stationary neck moves the eyes as well as rotating them.
        for (const float radius : {.10f, .14f}) for (const float yaw : {0.f, 25.f, -25.f}) {
            const float turn = yaw * std::numbers::pi_v<float> / 180;
            for (int i = 0; i < 50; ++i) {
                const float roll = side * std::min(i, 22) * std::numbers::pi_v<float> / 180;
                const float x = radius * std::sin(turn) + .16f * std::sin(roll) * std::cos(turn);
                const float y = .16f * (std::cos(roll) - 1);
                Check(!r.Send(x, float(side * std::min(i, 22)), y, yaw).x, "rolling about the neck alone cannot turn");
            }
            r.Hold();
        }
        for (const float yaw : {25.f, 55.f, 90.f}) {
            const float arc = .14f * std::sin(yaw * std::numbers::pi_v<float> / 180) * side;
            for (int i = 0; i < 40; ++i)
                Check(!r.Send(arc, 9.f * side, 0, yaw * side).x, "the eyes sweep an arc when looking around");
            r.Hold();
        }
    }
    Check(!r.Hold(.15f, 12, 55), "a single sway does not turn");
    r.Hold();
    r.hands.input.right.trigger = 1;
    r.feed.SetBoardTurbo(core::BoostWord{});
    bool boost = false, jump = false;
    for (int t = 0; t <= 80; ++t) {
        const float down = 1.f - std::abs(t - 40) / 40.f;
        r.arm_height = t < 40 ? -.7f : -.7f * down;
        Check(!r.Send(.14f * down, 12.f * down, -.29f * down).x, "bending then rising with the arms does not steer");
        boost |= (Buttons(r.game) & core::kPadLeftStick) != 0;
        jump |= (Buttons(r.game) & core::kPadA) != 0;
    }
    Check(boost && jump, "crouch and jump still reach the board");
    Rider menu;
    menu.Ready();
    menu.hands.input.right.trigger = 1;
    menu.feed.SetBoardTurbo(core::BoostWord{});
    menu.turn = false;  // the panel is distinguishing a short Menu press from a hold
    for (int t = 0; t <= 80; ++t) {
        const float down = 1.f - std::abs(t - 40) / 40.f;
        menu.arm_height = t < 40 ? -.7f : -.7f * down;
        menu.Send(.14f * down, 12.f * down, -.29f * down);
        Check(!(Buttons(menu.game) & (core::kPadLeftStick | core::kPadA)), "no gesture during the Menu decision");
    }
    menu.turn = true;
    menu.Hold();
    Check(!(Buttons(menu.game) & (core::kPadLeftStick | core::kPadA)), "the old crouch cannot fire on release");
}

void Interruptions() {
    Rider r;
    const auto interrupt = [&](auto change) {
        r.Ready();
        Check(r.Hold(.14f, 11) > 0, "establish a turn");
        change(true);
        Check(!r.Send(.14f, 11).x, "interrupt steering right away");
        change(false);
        Check(!r.Hold(.14f, 11), "the old turn cannot come back by itself");
    };
    interrupt([&](bool stop) { r.feed.Hold(stop); });
    interrupt([&](bool stop) { r.feed.OnMenu(stop ? core::MenuStick::Other : core::MenuStick::Analog); });
    interrupt([&](bool stop) { r.turn = !stop; });
    interrupt([&](bool stop) { r.hands.input.left.primary = stop; });
    interrupt([&](bool stop) { r.hands.input.left.stick_inactive = stop; });
    interrupt([&](bool stop) { r.hands.focused = !stop; });
    interrupt([&](bool stop) { r.tracked = !stop; });
    interrupt([&](bool stop) { r.game.silent = stop; });
    interrupt([&](bool stop) { if (stop) r.display += 300; });
    interrupt([&](bool stop) { if (stop) ++r.epoch; });
    interrupt([&](bool stop) {
        if (stop) r.recenter = core::RecenterRequest{1, core::CalibrationPosture::Board};
        else Check(!r.recenter, "same-frame manual recenter");
    });
    for (const char* ride : {"", R"(, "board": false, "motorcycle": true)", R"(, "board": false, "truck": true)"}) {
        r.game.firearm = ride;
        r.Ready();
        Check(!r.Hold(.14f, 11), "steer only on a confirmed board");
    }
    r.game.firearm = R"(, "board": true)";
    r.Ready();
    Check(r.Hold(.14f, 11) > 0, "a new board ride");
    r.game.vehicle = false;
    Check(!r.Send(.14f, 11).x, "no step on foot, even with a stale board marker");
}

}  // namespace

int main() {
    Turn();
    Takeover();
    LeavingList();
    LookAndJump();
    Interruptions();
    std::puts("board lean: ok");
}
