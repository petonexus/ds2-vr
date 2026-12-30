// Arms that swing as in a run, from the controllers to the button that the game takes for its own run.
#include "body_fixture.h"

#include <array>
#include <cmath>
#include <functional>
#include <iterator>

#ifdef DS2VR_WITH_REPLAYS
#include "../core/recorded_run_jump.h"
#endif

namespace {

constexpr int kRun = core::kPadLeftStick;

// How far the left stick of the last pad sample is from its middle, 0 to 1.
float Walked(const Game& game) {
    std::istringstream words(Sent(game, "pad xr"));
    std::string word;
    float x = 0, y = 0;
    for (int count = 1; words >> word; ++count) {
        if (count == 6) x = std::stof(word) / 32767;
        if (count == 7) y = std::stof(word) / 32767;
    }
    return std::hypot(x, y);
}

struct Rig {
    Game game;
    std::string fists = R"({"ok": true, "reach": true, "fighting": false, "touches": [0, 0]})";
    xr::BodyFeed body{[this](const std::string& request) { return request.starts_with("fists") ? fists : game.Reply(request); }};
    xr::ControllerFrame hands;
    core::Pose head{{}, {0, 1.7f, 0}};
    std::uint64_t now = 100;
    unsigned ms = 11;
    float turned = 0;                        // the player's own turn in the room, in degrees
    float period = 700, wide = 1, phase = 0;  // of a whole swing, in milliseconds, and how much of his own it is
    bool swings = false;
    bool ducks = false;  // the game's own stance
    bool flies = false;  // and it says nothing of a run meanwhile
    std::array<bool, 2> lost{};

    bool running = false, held = false, knows = true;  // the game's run, begun and ended by a press
    int presses = 0, strikes = 0, all = 0;
    unsigned ran = 0;

    explicit Rig(const char* uses = R"(, "hands": ["free", "free"], "bare": true)") {
        game.firearm = uses;
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        std::string why;
        Check(body.Begin(now, 600000, why), "start in the world");
        For(400);
    }
    void Walk(float forward) { hands.input.left.stick_y = forward; }
    // As he showed it on 2026-12-21: from the hip to the chest, elbows bent, inwards on the way up.
    core::Vec3 Hand(std::size_t side) const {
        const float out = std::sin(phase) * wide * (side ? 1.f : -1.f), way = side ? 1.f : -1.f;
        return {way * (.18f - .09f * out), -.53f + .20f * out, -(.05f + .12f * out)};
    }
    std::function<core::Vec3(std::size_t)> place;  // another movement than the swing
    core::Quat wrist{};                            // how the hands are turned from the head

    int Step() {
        now += ms;
        if (swings) phase += 6.2831853f * static_cast<float>(ms) / period;
        const float half = turned * 3.14159265f / 360;
        head.orientation = {0, std::sin(half), 0, std::cos(half)};
        for (std::size_t side = 0; side < 2; ++side) {
            const auto at = head.position + core::Rotate(head.orientation, place ? place(side) : Hand(side));
            (side ? hands.pose.right : hands.pose.left).grip = {!lost[side], !lost[side], {core::Multiply(head.orientation, wrist), at}};
        }
        auto frame = Frame(now);
        for (std::size_t eye = 0; eye < 2; ++eye) {
            const auto at = head.position + core::Rotate(head.orientation, {eye ? .03f : -.03f, 0, 0});
            const auto& q = head.orientation;
            frame.views[eye].pose = {{q.x, q.y, q.z, q.w}, {at.x, at.y, at.z}};
        }
        body.SetRun(knows ? std::optional(core::RunWord{running && !flies, false, ducks}) : std::nullopt);
        body.Send(frame, hands, true);
        const int buttons = Buttons(game);
        const bool down = buttons & kRun;
        if (down && !held) {
            ++presses;
            running = !running && Walked(game) > .01f;
        }
        held = down;
        if (Walked(game) <= .01f) running = false;
        if (running) ran += ms;
        strikes += (buttons & core::kPadB) != 0;
        all |= buttons;
        return buttons;
    }
    void For(unsigned total) { for (unsigned t = 0; t < total; t += ms) Step(); }
    void Rest() {
        swings = false;
        For(1500);
        Clear();
    }
    void Clear() { presses = strikes = all = 0, ran = 0; }
};

void Runs() {
    for (const unsigned ms : {8u, 11u, 14u, 33u}) {
        for (const float period : {550.f, 700.f, 950.f}) {
            for (const float wide : {1.f, .5f}) {
                Rig rig;
                rig.ms = ms, rig.period = period, rig.wide = wide;
                rig.Walk(1);
                rig.For(1000);
                Check(!rig.presses, "a walk with the arms at rest is a walk");
                rig.swings = true;
                rig.For(static_cast<unsigned>(period) + 100);
                Check(rig.running && rig.body.arms_run(), "one stride of the arms begins the run, and it is theirs");
                rig.Clear();
                rig.For(20000);
                Check(rig.running && !rig.presses && rig.ran > 19900, "and it holds between the strokes, with nothing pressed");
                rig.swings = false;
                rig.For(900);
                Check(!rig.running && !rig.body.arms_run() && rig.presses == 1, "arms that stop end it with one press");
                rig.Clear();
                rig.For(5000);
                Check(!rig.presses, "and the walk goes on");
            }
        }
    }
}

void OnlyWithTheStick() {
    Rig rig;
    rig.swings = true;
    rig.For(5000);
    Check(!rig.all, "arms that swing while standing press nothing");
    rig.Walk(.3f);
    rig.For(2000);
    Check(!rig.presses, "nor with the stick barely pushed");
    rig.Walk(1);
    rig.For(200);
    Check(rig.running, "the stick alone is missing then");
    rig.Walk(0);
    rig.For(1000);
    Check(!rig.running && rig.presses == 1, "a stick let go stops the player, and nothing is pressed for it");
    rig.Rest();
    for (const float rest : {.45f, .3f}) {  // a thumb on a hand that swings slips, and comes back less far
        rig.Walk(1);
        rig.swings = true;
        rig.For(2000);
        Check(rig.running, "a run");
        rig.Walk(.2f);
        rig.For(100);
        rig.Walk(rest);
        rig.For(600);
        rig.swings = false;
        rig.For(1500);
        Check(!rig.running, "a run that the arms began ends with them, however far the stick is pushed by then");
        rig.Rest();
    }
}

// His thumb on the hand that swings (session S017, voice 2125 s): half way, and the game ran at half its speed.
void HalfTheStick() {
    for (const float push : {.4f, .5f, .6f}) {
        Rig rig;
        rig.Walk(push);
        rig.For(500);
        Check(!rig.presses && Walked(rig.game) < .8f, "arms at rest walk as far as the stick is pushed");
        rig.swings = true;
        rig.For(1300);
        Check(rig.running, "half a push is enough for arms that run");
        for (int i = 0; i < 100; ++i) {
            rig.Step();
            Check(Walked(rig.game) > .98f, "and they run at full speed");
        }
        rig.swings = false;
        rig.For(1500);
        Check(!rig.running && Walked(rig.game) < .8f, "until they rest");
    }
}

void TheClick() {
    Rig rig;
    const auto click = [&] {
        rig.hands.input.left.stick_click = true;
        rig.For(130);
        rig.hands.input.left.stick_click = false;
        rig.For(300);
    };
    rig.Walk(1);
    click();
    Check(rig.running && rig.presses == 1 && !rig.body.arms_run(), "the click runs as today, at the game's own speed");
    rig.For(1000);
    rig.swings = true;
    rig.For(3000);
    Check(rig.running && rig.presses == 1 && rig.body.arms_run(), "arms that swing during it make it as fast as their own run");
    rig.swings = false;
    rig.For(3000);
    Check(rig.running && rig.presses == 1 && !rig.body.arms_run(), "and do not end it");
    click();
    Check(!rig.running && rig.presses == 2, "and the click ends it as today");
    rig.swings = true;
    rig.For(2000);
    Check(rig.running && rig.presses == 3, "arms alone run");
    click();
    rig.For(3000);
    Check(!rig.running && rig.presses == 4, "the click ends that run too, and the arms do not take it back");
    rig.Rest();
    rig.swings = true;
    rig.For(1000);
    Check(rig.running && rig.presses == 1, "until they have rested");
}

void TheRoom() {
    Rig rig;
    rig.Walk(1);
    for (int i = 0; i < 400; ++i) {  // walking around the room and looking about, with the hands at rest
        rig.head.position = {.6f * std::sin(i * .02f), 1.7f + .03f * std::sin(i * .2f), .6f * std::cos(i * .02f)};
        rig.turned = 70 * std::sin(i * .06f);
        rig.Step();
    }
    Check(!rig.presses, "steps, turns and a nodding head are no swing");
    rig.head.position = {0, 1.7f, 0};
    rig.turned = 0;
    rig.For(1000);
    for (int i = 0; i < 300; ++i) {  // leaning over and up again
        rig.head.position.z = -.25f * std::sin(i * .06f);
        rig.Step();
    }
    Check(!rig.presses, "nor is a lean");
    rig.hands.input.right.stick_x = 1;
    rig.For(3000);
    Check(!rig.presses, "nor a turn by stick");
    rig.swings = true;
    rig.For(1000);
    Check(rig.running, "but the arms run while the stick turns");
    rig.hands.input.right.stick_x = 0;
    for (int i = 0; i < 400; ++i) {
        rig.turned = .5f * i;
        rig.Step();
    }
    Check(rig.running && rig.presses == 1, "and while the player turns");
}

void OtherMovements() {
    struct Movement { const char* name; std::function<core::Vec3(std::size_t, float)> at; };
    const auto wave = [](float t, float period) { return .5f - .5f * std::cos(6.2831853f * t / period); };
    const std::array movements{
        Movement{"punches in turn", [&](std::size_t side, float t) {
            const float out = wave(t + (side ? 0 : .4f), .8f);
            return core::Vec3{side ? .15f : -.15f, -.34f + .22f * out, -.18f - .40f * out}; }},
        Movement{"a guard", [&](std::size_t side, float t) {
            const float shift = .06f * wave(t + (side ? 0 : .3f), .6f);
            return core::Vec3{side ? .12f : -.12f, -.18f + shift, -.25f - shift}; }},
        Movement{"both hands together", [&](std::size_t side, float t) {
            const float out = wave(t, .7f);
            return core::Vec3{side ? .15f : -.15f, -.70f + .40f * out, -.02f - .2f * out}; }},
        Movement{"one arm alone", [&](std::size_t side, float t) {
            const float out = side ? wave(t, .7f) : 0;
            return core::Vec3{side ? .15f : -.15f, -.70f + .40f * out, -.02f - .2f * out}; }},
        Movement{"a hand to the hip and back", [&](std::size_t side, float t) {
            const float down = side ? 0 : wave(t, 1.2f);
            return core::Vec3{side ? .15f : -.15f, -.35f - .40f * down, -.35f + .3f * down}; }},
        Movement{"a hand to the ear", [&](std::size_t side, float t) {
            const float up = side ? 0 : wave(t, 1.2f);
            return core::Vec3{side ? .2f : -.2f, -.70f + .66f * up, -.15f + .2f * up}; }},
        Movement{"a hand to the mouth", [&](std::size_t side, float t) {
            const float up = side ? wave(t, 1.2f) : 0;
            return core::Vec3{side ? .2f - .18f * up : -.2f, -.70f + .6f * up, -.15f}; }},
        Movement{"a hand over the shoulder", [&](std::size_t side, float t) {
            const float up = side ? wave(t, 1.3f) : 0;
            return core::Vec3{.2f * (side ? 1 : -1), -.70f + .55f * up, -.15f + .25f * up}; }},
        Movement{"a throw", [&](std::size_t side, float t) {
            const float u = wave(t, 1.4f);
            return core::Vec3{.2f * (side ? 1 : -1), side ? -.60f + .5f * u : -.65f, side ? .15f - .65f * u : -.15f}; }},
        Movement{"hands on the straps", [&](std::size_t side, float t) {
            const float sway = .02f * std::sin(9 * t + (side ? 3.f : 0));
            return core::Vec3{side ? .12f : -.12f, -.40f + sway, -.16f + sway}; }},
        Movement{"a rifle in both hands", [&](std::size_t side, float t) {
            const float sway = .08f * std::sin(9 * t);
            return core::Vec3{side ? .05f : -.02f, -.35f + (side ? sway : -sway), -.2f - (side ? -.1f : .15f)}; }},
        Movement{"talking with the hands", [&](std::size_t side, float t) {
            const float a = std::sin(5 * t + (side ? 1.3f : 0)), b = std::sin(3.1f * t + (side ? 0 : 2.f));
            return core::Vec3{(side ? 1 : -1) * (.2f + .08f * a), -.40f + .10f * b, -.3f - .1f * a}; }}};
    for (const auto& movement : movements) {
        for (const unsigned ms : {8u, 33u}) {
            Rig rig;
            rig.ms = ms;
            rig.Walk(1);
            const auto began = rig.now;
            rig.place = [&](std::size_t side) { return movement.at(side, static_cast<float>(rig.now - began) / 1000); };
            rig.For(12000);
            Check(!rig.presses, std::string("no run from ") + movement.name);
        }
    }
}

void OtherUses() {
    struct Use { const char* name; std::function<void(Rig&)> set; bool runs; };
    const std::array uses{
        Use{"the mod's panel", [](Rig& r) { r.body.Hold(true); }, false},
        Use{"the headset's menu", [](Rig& r) { r.hands.focused = false; }, false},
        Use{"a page of the game", [](Rig& r) { r.body.OnMenu(core::MenuStick::List); }, false},
        Use{"a seat", [](Rig& r) { r.game.vehicle = true; }, false},
        Use{"a rope", [](Rig& r) { r.game.firearm += R"(, "rope": true)"; }, false},
        Use{"a ladder", [](Rig& r) { r.game.firearm += R"(, "ladder": true)"; }, false},
        Use{"a crouch", [](Rig& r) { r.game.crouched = true; r.ducks = true; }, false},
        Use{"eyes that the animation holds low, as in a fight", [](Rig& r) { r.game.crouched = true; }, true},
        Use{"cargo in both hands", [](Rig& r) { r.game.firearm = R"(, "hands": ["cargo", "cargo"])"; }, false},
        Use{"cargo in one hand", [](Rig& r) { r.game.firearm = R"(, "hands": ["free", "cargo"])"; }, true},
        Use{"a gun that is carried", [](Rig& r) { r.game.armed = true; }, true},
        Use{"a gun held by both hands", [](Rig& r) { r.game.armed = r.game.aimed = true; }, false},
        Use{"a gun that is aimed", [](Rig& r) { r.game.armed = true; r.hands.input.right.squeeze = 1; }, false},
        Use{"a gun that fires", [](Rig& r) { r.game.armed = true; r.hands.input.right.trigger = 1; }, false},
        Use{"closed fists", [](Rig& r) { r.hands.input.left.squeeze = r.hands.input.right.squeeze = 1; }, true}};
    for (const auto& use : uses) {
        Rig rig;
        rig.Walk(1);
        use.set(rig);
        rig.For(1000);
        rig.Clear();
        rig.swings = true;
        rig.For(3000);
        Check(use.runs ? rig.running && rig.presses == 1 : !rig.presses, std::string(use.runs ? "arms run with " : "arms do not run with ") + use.name);
        Check(!rig.strikes, std::string("and do not strike with ") + use.name);
    }
    Rig rig;
    rig.Walk(1);
    rig.swings = true;
    rig.For(1500);
    Check(rig.running, "a run");
    rig.Clear();
    rig.game.vehicle.reset();
    rig.For(120);
    rig.game.vehicle = false;
    rig.For(1500);
    Check(rig.running && !rig.presses, "that a missing word on the player's action does not interrupt");
    for (int i = 0; i < 4; ++i) {  // uphill the animation leans so far that its eyes count as crouched
        rig.game.crouched = !(i % 2);
        rig.For(800);
    }
    Check(rig.running && !rig.presses, "nor a body that leans into the hill");
    rig.game.armed = rig.game.aimed = true;
    rig.For(500);
    Check(!rig.running, "a hand that takes the gun ends it");
}

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_rope.inl"

// A tool that is only carried swings with the arm. While it shows where it goes, the hands are not running.
void WithATool() {
    const auto pump = [](Rig& rig) {
        const auto began = rig.now;
        rig.place = [&rig, began](std::size_t side) {
            const int ms = static_cast<int>(rig.now - began);
            std::size_t i = 0;
            while (i + 2 < std::size(kWithTheRope) && kWithTheRope[i + 1].ms <= ms) ++i;
            const auto &a = kWithTheRope[i], &b = kWithTheRope[i + 1];
            const float part = std::clamp(float(ms - a.ms) / float(b.ms - a.ms), 0.f, 1.f);
            const auto &from = side ? a.right : a.left, &to = side ? b.right : b.left;
            return from + (to - from) * part;
        };
        rig.For(3300);
    };
    const auto ready = [](Rig& rig) {
        rig.game.armed = true;
        rig.game.firearm = R"(, "hands": ["busy", "busy"], "builder": 107, "builder_ready": true)";
        rig.Walk(.61f);  // as far as his thumb went
        rig.For(1000);
        rig.Clear();
    };
    for (const unsigned ms : {8u, 11u, 14u, 33u}) {
        Rig rig;
        rig.ms = ms;
        ready(rig);
        Check(Walked(rig.game) < .8f, "his thumb alone walks");
        pump(rig);
        Check(rig.running && rig.body.arms_run() && rig.ran > 1800, "his arms run with a tool in the hand");
        Check(Walked(rig.game) > .98f, "and as fast as the game goes");
        Check(!(rig.all & ~kRun) && !rig.strikes, "with no other button");
    }
    for (const bool right : {false, true}) {
        Rig rig;
        ready(rig);
        (right ? rig.hands.input.right : rig.hands.input.left).trigger = 1;
        rig.For(100);
        pump(rig);
        Check(!rig.presses && !rig.body.arms_run(), "a tool that is being placed does not run");
    }
}
#endif

// Out of a run he brings both fists up before his face. The guard is the game's two triggers, which fists that run let go. The
// fists are just closed here: by themselves such fingers press neither trigger to the end.
void Guard() {
    Rig rig;
    rig.Walk(1);
    rig.swings = true;
    rig.For(3000);
    Check(rig.running, "a run before the guard");
    for (auto* hand : {&rig.hands.input.left, &rig.hands.input.right}) hand->squeeze = hand->trigger = .6f;
    rig.wrist = {0, 0, 1, 0};  // the forearms upright
    rig.place = [](std::size_t side) { return core::Vec3{side ? .10f : -.10f, -.15f, -.25f}; };
    rig.For(250);
    Check(Triggers(rig.game) == std::pair(255, 255), "arms that go up in a run guard at once");
    rig.For(700);
    Check(Triggers(rig.game) == std::pair(255, 255) && !rig.running, "and the run ends");
}

void Fists() {
    for (const unsigned ms : {8u, 11u, 33u}) {
        for (const float period : {450.f, 550.f, 700.f}) {
            Rig rig;
            rig.ms = ms, rig.period = period;
            rig.Walk(1);
            auto& input = rig.hands.input;
            input.left.squeeze = input.right.squeeze = input.left.trigger = input.right.trigger = 1;  // whole fists
            rig.For(1000);
            rig.Clear();
            rig.swings = true;
            for (unsigned t = 0; t < 10000; t += ms) {
                // The game takes the closed index for a hand on the strap for as long as it gets the trigger.
                const bool braced = Triggers(rig.game).first > 30 || Triggers(rig.game).second > 30;
                rig.game.firearm = braced ? R"(, "hands": ["strap", "strap"])" : R"(, "hands": ["free", "free"], "bare": true)";
                rig.Step();
                if (t > 2 * period) Check(Triggers(rig.game) == std::pair(0, 0), "fists that run hold no strap");
            }
            Check(rig.running && rig.presses == 1, "closed fists run");
            Check(!rig.strikes, "and strike nobody, with an enemy in reach");
            rig.swings = false;
            rig.For(1200);
            Check(!rig.running && Triggers(rig.game).first == 255, "at rest they take the straps again");
        }
    }
    // Fists that swing forward from the belt, which alone the punch recogniser would take.
    {
        Rig rig;
        rig.Walk(1);
        rig.hands.input.left.squeeze = rig.hands.input.right.squeeze = 1;
        const auto began = rig.now + 500;
        rig.place = [&](std::size_t side) {
            const float t = rig.now < began ? 0 : static_cast<float>(rig.now - began);
            const float up = .5f + .5f * std::sin(6.2831853f * t / 514) * std::min(1.f, t / 150) * (side ? 1.f : -1.f);
            return core::Vec3{(side ? 1.f : -1.f) * (.20f + .01f * up), -.53f + .16f * up, -.08f - .25f * up};
        };
        rig.For(6000);
        Check(rig.running && !rig.strikes, "swinging fists do not strike beside an enemy");
    }
    // Bent elbows that pump level at the belt, as in the simulator run S102 trial 004. The hands stay above the belt
    // that the run asks for, so nothing but the other arm tells them from punches. Lower and higher, wide and narrow, on an arc.
    int all = 0;
    std::string worst;
    for (const char* people : {R"({"ok": true, "fighting": false, "touches": [0, 0]})", R"({"ok": true, "reach": true, "fighting": false, "touches": [0, 0]})",
                               R"({"ok": true, "reach": true, "fighting": false, "touches": [0, 0], "gaps": [40, 40]})"})
        for (const unsigned ms : {8u, 11u, 33u}) for (const float height : {-.44f, -.56f}) for (const float out : {.12f, .27f})
            for (const float reach : {.13f, .19f, .24f}) for (const float rate : {1.3f, 1.8f}) for (const float arc : {0.f, .08f}) {
                Rig rig;
                rig.fists = people, rig.ms = ms;
                rig.Walk(.8f);
                auto& input = rig.hands.input;
                input.left.squeeze = input.right.squeeze = .9f, input.left.trigger = input.right.trigger = .6f;
                const auto began = rig.now + 400;
                rig.place = [&](std::size_t side) {
                    const float t = rig.now < began ? 0 : static_cast<float>(rig.now - began) / 1000;
                    const float way = std::sin(6.2831853f * rate * t) * (side ? 1.f : -1.f);
                    return core::Vec3{side ? .24f : -.24f, height + .04f * way * way + arc * way, -out - reach * way};
                };
                rig.For(1800);
                if (!rig.strikes) continue;
                ++all;
                if (worst.empty()) worst = "at " + std::to_string(height) + " m, " + std::to_string(out) + " ahead, reach " + std::to_string(reach) + ", " + std::to_string(rate) + " Hz, " + std::to_string(ms) + " ms";
            }
    Check(!all, "arms that pump on a run strike nobody: " + std::to_string(all) + " of 432 do, first " + worst);
    // The same low fists in turn are blows of a player who stands: there is no run that they could belong to.
    for (const float walk : {0.f, .8f}) {
        Rig rig;
        rig.fists = R"({"ok": true, "reach": true, "fighting": false, "touches": [0, 0]})";
        rig.Walk(walk);
        rig.hands.input.left.squeeze = rig.hands.input.right.squeeze = .9f;
        const auto began = rig.now + 400;
        rig.place = [&](std::size_t side) {
            const float t = rig.now < began ? 0 : std::min(.4f, static_cast<float>(rig.now - began) / 1000);
            const float way = std::cos(3.1415927f * t / .4f) * (side ? 1.f : -1.f);
            return core::Vec3{side ? .20f : -.20f, -.43f, -.27f + .2f * way};
        };
        rig.For(1500);
        Check((rig.strikes > 0) == !walk, walk ? "low fists in turn on a run are its arms" : "and of a player who stands they are blows");
    }
    // A real punch out of a run.
    Rig rig;
    rig.Walk(1);
    rig.hands.input.left.squeeze = rig.hands.input.right.squeeze = 1;
    rig.swings = true;
    rig.For(3000);
    rig.Clear();
    const auto from = std::array{rig.Hand(0), rig.Hand(1)};
    const auto began = rig.now;
    rig.place = [&](std::size_t side) {
        const float t = static_cast<float>(rig.now - began) / 1000;
        const core::Vec3 guard{side ? .15f : -.15f, -.30f, -.18f}, hit{.05f, -.12f, -.62f};
        const auto way = [](core::Vec3 a, core::Vec3 b, float u) { return a + (b - a) * std::min(1.f, std::max(0.f, u)); };
        const auto up = way(from[side], guard, t / .25f);
        return side ? way(up, hit, (t - .4f) / .15f) : up;
    };
    rig.For(900);
    Check(rig.strikes, "a punch after a run is a punch");
}

// A punch straight out of the swing, wherever the arms are, with no guard before it. The other arm goes on swinging or comes up.
// Nobody is known to be near, or somebody is, 95 cm ahead of the eyes.
void OutOfTheSwing() {
    int all = 0, missed = 0;
    for (const float speed : {3.5f, 2.5f}) for (const bool near_him : {false, true}) for (const unsigned ms : {8u, 11u, 33u}) for (const std::size_t side : {0u, 1u})
        for (const bool swings_on : {false, true}) for (const float high : {-.14f, -.28f}) for (int eighth = 0; eighth < 8; ++eighth) {
            Rig rig;
            rig.ms = ms;
            const auto look = [&] {
                const auto gap = [&](std::size_t hand) {
                    const auto at = rig.place ? rig.place(hand) : rig.Hand(hand);
                    return std::to_string(std::lround(100 * std::hypot(at.x, at.z + .95f)));
                };
                rig.fists = near_him ? R"({"ok": true, "reach": true, "fighting": false, "touches": [0, 0], "gaps": [)" + gap(0) + ", " + gap(1) + "]}"
                                     : R"({"ok": true, "fighting": false, "touches": [0, 0]})";
            };
            const auto go = [&](unsigned total) { for (unsigned t = 0; t < total; t += ms) look(), rig.Step(); };
            rig.Walk(1);
            rig.hands.input.left.squeeze = rig.hands.input.right.squeeze = 1;
            rig.swings = true;
            go(2100 + static_cast<unsigned>(rig.period) * eighth / 8);
            Check(rig.running && !rig.strikes, "the arms run, and strike nobody");
            const auto from = std::array{rig.Hand(0), rig.Hand(1)};
            const auto began = rig.now;
            const core::Vec3 hit{side ? .05f : -.05f, high, -.62f}, guard{side ? -.15f : .15f, -.30f, -.20f};
            const float took = core::Length(hit - from[side]) / speed;
            rig.place = [&](std::size_t hand) {
                const float t = static_cast<float>(rig.now - began) / 1000;
                const auto smooth = [](float u) { u = std::min(1.f, std::max(0.f, u)); return u * u * (3 - 2 * u); };
                if (hand == side) return from[side] + (hit - from[side]) * (t < took ? smooth(t / took) : 1 - .6f * smooth((t - took) / .25f));
                return swings_on ? rig.Hand(hand) : from[hand] + (guard - from[hand]) * smooth(t / .25f);
            };
            go(500);
            ++all;
            if (rig.strikes) continue;
            ++missed;
            std::fprintf(stderr, "%.1f m/s, %s hand %zu, %u ms, other %s, high %.2f, from %.2f %.2f ahead\n", speed, near_him ? "near" : "unknown", side, ms,
                                  swings_on ? "swings on" : "comes up", high, from[side].y, -from[side].z);
        }
    Check(!missed, "a punch out of the swing of a run is a punch: " + std::to_string(missed) + " of " + std::to_string(all) + " are lost");
}

// He runs with his arms at somebody and strikes before he is there. The run goes on until then, and B stops him in front of him.
// Meanwhile he may steer, or swing the other arm out of sight.
void AtHim() {
    enum class Meanwhile { Nothing, Steers, Turns, Lost };
    for (const unsigned ms : {8u, 11u, 33u}) for (const std::size_t side : {0u, 1u}) for (const unsigned comes : {200u, 300u})
        for (const auto what : {Meanwhile::Nothing, Meanwhile::Steers, Meanwhile::Turns, Meanwhile::Lost}) {
        Rig rig;
        rig.ms = ms;
        rig.Walk(1);
        rig.hands.input.left.squeeze = rig.hands.input.right.squeeze = 1;
        rig.swings = true;
        std::uint64_t there = ~0ull;
        const auto go = [&] {
            const auto in = there > rig.now ? std::min<std::uint64_t>(there - rig.now, 999) : 0;
            const auto meets = in <= core::kMeetsMs ? std::to_string(in) : std::string("null");
            rig.fists = R"({"ok": true, "reach": false, "meets": [)" + meets + ", " + meets + R"(], "fighting": false, "touches": [0, 0]})";
            return rig.Step();
        };
        while (rig.phase < 6.2831853f * 3) go();
        Check(rig.running, "the arms run");
        rig.Clear();
        const auto from = rig.Hand(side);
        const auto began = rig.now;
        there = began + comes;
        const core::Vec3 hit{side ? .05f : -.05f, -.2f, -.62f};
        rig.place = [&](std::size_t hand) {
            const float u = std::min(1.f, static_cast<float>(rig.now - began) / 180);
            return hand == side ? from + (hit - from) * (u * u * (3 - 2 * u)) : rig.Hand(hand);
        };
        while (!rig.strikes && rig.now < began + 600) {
            const bool meanwhile = rig.now >= began + 150;  // the punch has been recognised
            if (what == Meanwhile::Steers) rig.hands.input.right.stick_x = meanwhile ? .6f : 0;
            if (what == Meanwhile::Turns) rig.hands.input.right.stick_x = meanwhile && rig.now < began + 180 ? 1.f : 0.f;
            if (what == Meanwhile::Lost) rig.lost[1 - side] = meanwhile && rig.now < began + 220;
            const bool strikes = go() & core::kPadB;
            Check(strikes || rig.now >= there || (rig.running && Walked(rig.game) > .5f), "he runs on until he is at him");
            Check(!strikes || Walked(rig.game) < .01f, "and stands for the blow");
        }
        Check(rig.strikes && rig.now + 2 * ms >= there && rig.now <= there + 60 + 3 * ms, "which comes as he gets there: " + std::to_string(int(what)) + " " + std::to_string(ms) + " ms, " + std::to_string(static_cast<int>(rig.now - there)));
        for (int i = 0; i < 5; ++i) go();
        Check(!rig.presses, "the button of the run stays up beside that of the blow");
    }
}

void Lost() {
    for (const std::size_t side : {0u, 1u}) {
        Rig rig;
        rig.Walk(1);
        rig.swings = true;
        rig.For(1500);
        for (int i = 0; i < 20; ++i) {  // the hand behind the hip is out of sight for a tenth of a second, again and again
            rig.lost[side] = true;
            for (unsigned t = 0; t < 100; t += rig.ms) {
                rig.Step();
                Check(Walked(rig.game) > .9f, "and the player does not stumble over it");
            }
            rig.lost[side] = false;
            rig.For(250);
        }
        Check(rig.running && rig.presses == 1, "a hand out of sight for a moment keeps the run");
        rig.lost[side] = true;
        rig.For(1200);
        Check(!rig.running, "one that stays away ends it");
        rig.lost[side] = false;
        rig.For(1200);
        Check(rig.running, "and it begins again with the hand");
        rig.knows = false;
        rig.Clear();
        rig.For(3000);
        Check(!rig.presses, "without the game's word nothing is pressed");
    }
}

constexpr auto kPack = R"(, "hands": ["free", "free"], "bare": true, "backpack": true)";

void BraceInStride() {
    for (const auto reach : {core::ArmReach{}, core::ArmReach{{60, 70}}})
    for (const unsigned ms : {8u, 11u, 33u}) for (const bool run : {false, true}) for (const float up : {-.28f, -.39f, -.24f}) {
        const bool spread = up == -.28f;
        Rig r(kPack);
        r.body.SetArmReach(reach);
        r.ms = ms;
        r.Walk(1);
        r.swings = run;
        r.For(1500);
        Check(r.running == run && !r.body.arms_open() && Triggers(r.game) == std::pair{0, 0}, "ordinary strides need no brace");
        r.Clear();
        r.body.TakeTicks();
        r.place = [spread, up, reach](std::size_t side) {
            const float sign = side ? 1.f : -1.f;
            return spread ? core::Vec3{sign * (reach.measured() ? .43f : .56f), up, -.05f} : core::Vec3{sign * .16f, up, -.03f};
        };
        if (!spread) {
            r.hands.input.left.squeeze = 1;
            r.Step();
            const auto left = r.body.TakeTicks();
            Check(left.left.Any() && !left.right.Any(), "only the glove that found the left strap clicks");
            r.hands.input.right.squeeze = 1;
            r.Step();
            const auto right = r.body.TakeTicks();
            Check(right.right.Any() && !right.left.Any(), "the other strap clicks independently");
        } else {
            r.For(70);
            Check(!r.body.arms_open() && Triggers(r.game) == std::pair{0, 0}, "passing through on the way up does not brace");
        }
        r.For(120);
        Check(r.body.arms_open() == spread, "only spread arms request support without grips");
        r.game.firearm = R"(, "hands": ["strap", "strap"], "backpack": true)";
        for (unsigned t = 0; t < 1600; t += ms) {
            r.Step();
            Check(Triggers(r.game) == std::pair{255, 255}, "both ways brace on every stride before any warning");
            const auto kept = r.body.TakeTicks();
            Check(!kept.left.Any() && !kept.right.Any(), "no pulsing while holding on");
        }
        Check(r.running == run && r.body.arms_run() == run && !r.all, "bracing neither toggles the run nor jumps, strikes or removes the pack");
        r.game.nearby = "[true, false]";
        r.Step();
        Check(Triggers(r.game) == std::pair{0, 0}, "nearby cargo takes priority on that very frame");
        r.hands.input.left.squeeze = r.hands.input.right.squeeze = 0;
        r.place = {};
        r.game.nearby = "[false, false]";
        r.For(100);
        Check(!r.body.arms_open() && Triggers(r.game) == std::pair{0, 0}, "lowering the hands releases the brace");
    }
}

void LetGoOutOfSight() {
    Rig r(kPack);
    r.Walk(1);
    r.swings = true;
    r.For(1500);
    r.place = [](std::size_t i) { return core::Vec3{i ? .16f : -.16f, -.39f, -.03f}; };
    r.hands.input.left.squeeze = r.hands.input.right.squeeze = 1;
    r.For(900);
    Check(r.running && r.body.arms_run() && Triggers(r.game) == std::pair{255, 255}, "braced in a run");
    r.lost[1] = true;
    r.hands.input.right.squeeze = 0;
    r.For(500);
    Check(!r.running && Triggers(r.game) == std::pair{0, 0}, "an unseen hand letting go cannot keep the run or both triggers");
}

// His own run, jump and run again. The wind-up before the throw is no end of the run, and neither is the landing.
void OverAJump() {
#ifdef DS2VR_WITH_REPLAYS
    using his_run::kRunAndJump;
    for (const unsigned ms : {8u, 11u, 14u, 33u}) {
        // How long the game says nothing of a run once he is up, as in a jump off a ledge, and whether the left hand is out of sight
        // for a moment as it comes down.
        for (const auto& [silent, blind] : {std::pair{0u, false}, {600u, false}, {1200u, false}, {0u, true}}) {
            Rig rig(kPack);
            rig.ms = ms;
            const auto began = rig.now;
            std::size_t row = 0;
            std::uint64_t jumped = 0;
            rig.place = [&](std::size_t side) {
                const auto &from = kRunAndJump[row], &to = kRunAndJump[row + 1];
                const auto &a = side ? from.right : from.left, &b = side ? to.right : to.left;
                const float part = std::clamp((static_cast<float>(rig.now - began) - from.ms) / (to.ms - from.ms), 0.f, 1.f);
                const auto mix = [&](int i) { return (a[i] + (b[i] - a[i]) * part) / 1000; };
                return core::Vec3{mix(0), mix(1), mix(2)};
            };
            while (rig.now - began < static_cast<std::uint64_t>(std::end(kRunAndJump)[-1].ms)) {
                while (row + 2 < std::size(kRunAndJump) && kRunAndJump[row + 1].ms <= static_cast<int>(rig.now - began)) ++row;
                for (std::size_t side = 0; side < 2; ++side) rig.lost[side] = (side ? kRunAndJump[row].right : kRunAndJump[row].left)[0] == 9999;
                rig.Walk(kRunAndJump[row].stick / 100.f);
                rig.flies = jumped && rig.now - jumped < silent;
                rig.lost[0] = rig.lost[0] || (blind && jumped && rig.now - jumped > 700 && rig.now - jumped < 1100);
                if ((rig.Step() & core::kPadA) && !jumped) {
                    jumped = rig.now;
                    Check(rig.running && rig.presses == 1, "he still runs as he leaves the ground, " + std::to_string(ms) + " ms a frame");
                }
                Check(!rig.body.arms_open(), "running, jumping and landing do not spread both arms for balance");
            }
            Check(jumped && rig.running && rig.presses == 1, "and runs on, by the one press that began it: " + std::to_string(rig.presses) + " after " + std::to_string(silent) + (blind ? " blind" : ""));
            rig.place = {};
            rig.flies = false;
            rig.For(900);
            Check(!rig.running && rig.presses == 2, "arms that rest then end it as before");
        }
    }
#endif
    const auto raise = [](Rig& rig, bool quiet = false) {
        const auto began = rig.now;
        rig.place = [&rig, began](std::size_t side) {
            const float up = std::min(1.f, static_cast<float>(rig.now - began) / 220);
            return core::Vec3{side ? .24f : -.24f, -.7f + 1.f * up, -.3f};
        };
        for (unsigned t = 0; t < 500; t += rig.ms) if (rig.Step() & core::kPadA) rig.flies = quiet;
        rig.place = [](std::size_t side) { return core::Vec3{side ? .24f : -.24f, -.7f, 0}; };
    };
    Rig still;
    still.Walk(1);
    still.swings = true;
    still.For(3000);
    raise(still);
    still.For(900);
    Check(!still.running && still.presses == 2 && (still.all & core::kPadA), "a jump with arms at rest after it goes on as a walk");
    still.place = [](std::size_t side) { return core::Vec3{side ? .24f : -.24f, -.6f, -.1f}; };
    still.For(500);
    Check(!still.running && still.presses == 2, "and hands that only move then begin no run");
    Rig one;
    one.Walk(1);
    one.swings = true;
    one.For(3000);
    raise(one);
    one.place = [&one](std::size_t side) { return core::Vec3{side ? .24f : -.24f, side ? -.6f + .05f * std::sin(one.now * .02f) : -.7f, 0}; };
    one.For(900);
    Check(!one.running && one.presses == 2, "nor is one hand that moves a run");
    Rig clicked;
    clicked.Walk(1);
    clicked.hands.input.left.stick_click = true;
    clicked.For(130);
    clicked.hands.input.left.stick_click = false;
    clicked.For(1000);
    clicked.swings = true;
    clicked.For(3000);
    raise(clicked, true);
    clicked.For(300);
    clicked.flies = false;
    clicked.For(1500);
    Check(clicked.running && clicked.presses == 1 && (clicked.all & core::kPadA), "a run of his click is his own over a jump too");
    Rig walks;
    walks.Walk(1);
    walks.For(1000);
    raise(walks);
    walks.For(2000);
    Check(!walks.presses && (walks.all & core::kPadA), "and a jump out of a walk begins no run");
}

}  // namespace

int main() {
    BraceInStride();
    LetGoOutOfSight();
    Runs();
    OverAJump();
    OnlyWithTheStick();
    HalfTheStick();
    TheClick();
    TheRoom();
    OtherMovements();
    OtherUses();
#ifdef DS2VR_WITH_REPLAYS
    WithATool();
#endif
    Guard();
    Fists();
    OutOfTheSwing();
    AtHim();
    Lost();
}
