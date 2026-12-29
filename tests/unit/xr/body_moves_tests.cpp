// The gestures of the body and the hands, from the controllers to the button that each one stands for.
#include "body_fixture.h"

#include <array>
#include <cmath>
#include <numbers>
#include <string>

#ifdef DS2VR_WITH_REPLAYS
#include "../core/recorded_shake.h"
#include "../core/recorded_drink.h"
#include "recorded_xr_straps.inl"
#else
constexpr core::Vec3 kStrapL{.15f, -.22f, .03f}, kStrapR = kStrapL, kAwayL{.28f, -.35f, .18f}, kAwayR = kAwayL;
#endif

namespace {

struct Rig {
    Game game;
    std::string uses = R"("free", "free")", more = R"(, "backpack": true)";
    std::string fists = R"({"ok": true, "reach": false, "fighting": false, "touches": [0, 0]})";
    std::string canteen = R"({"ok": true, "fresh": false})";
    int looks = 0, drinks = 0;  // how often the game was asked where the canteen is, and to drink from it
    std::string noted;          // what the mod said of the canteen for the log
    xr::BodyFeed feed{[this](const std::string& request) {
        if (request.starts_with("fists")) return fists;
        if (request.starts_with("drink note ")) return noted += request.substr(11) + ";", std::string(R"({"ok": true})");
        if (request.starts_with("drink")) return ++(request == "drink ask" ? drinks : looks), canteen;
        if (!request.starts_with("arms sample")) return game.Reply(request);
        game.requests.push_back(request);
        return R"({"ok": true, "near": )" + game.nearby + R"(, "weapon": )" + (game.armed ? "true" : "false") +
               R"(, "aim": false, "vehicle": )" + (game.vehicle.value_or(false) ? "true" : "false") + more + R"(, "hands": [)" + uses + "]}";
    }};
    xr::ControllerFrame c;
    core::Vec3 head{0, 1.7f, 0};
    float pitch = 0;
    std::array<core::Pose, 2> grips{};
    std::uint64_t tick = 100;
    int all = 0;                       // every button since the last Clear
    std::pair<int, int> triggers{};    // of the last frame
    std::array<int, 2> pulled{};       // the most that each trigger was pulled since the last Clear
    int stick = 0;                     // the left stick's furthest push to a side since then

    Rig() {
        c.focused = true;
        c.input.left = c.input.right = {.active = true, .thumb_known = true};
        Lower();
        std::string why;
        Check(feed.Begin(100, 600000, why), "take the pad for the gestures");
        Run(600);
        Check(!all && triggers == std::pair{0, 0}, "arms that hang press nothing");
    }
    xr::HandInput& Input(std::size_t side) { return side ? c.input.right : c.input.left; }
    // Out to the hand's own side, up from the eyes, and ahead.
    void Put(std::size_t side, float out, float up, float ahead, core::Quat turned = {}) {
        grips[side] = {turned, head + core::Vec3{side ? out : -out, up, -ahead}};
    }
    void Lower() { for (std::size_t side = 0; side < 2; ++side) Put(side, .2f, -.7f, 0); }
    void Close(std::size_t side, float squeeze, float trigger = 0) { Input(side).squeeze = squeeze, Input(side).trigger = trigger; }
    void Clear() { all = stick = 0, pulled = {}; }
    void Frame1() {
        game.requests.clear();
        auto frame = Frame(tick += 11);
        for (std::size_t eye = 0; eye < 2; ++eye)
            frame.views[eye].pose = {{std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)}, {head.x + (eye ? .03f : -.03f), head.y, head.z}};
        for (std::size_t side = 0; side < 2; ++side) (side ? c.pose.right : c.pose.left).grip = {true, true, grips[side]};
        feed.Send(frame, c);
        all |= Buttons(game);
        triggers = Triggers(game);
        pulled = {std::max(pulled[0], triggers.first), std::max(pulled[1], triggers.second)};
        std::istringstream words(Sent(game, "pad xr"));
        std::string word;
        for (int count = 1; words >> word; ++count)
            if (count == 6 && std::abs(std::stoi(word)) > std::abs(stick)) stick = std::stoi(word);
    }
    void Run(unsigned ms) { for (unsigned t = 0; t < ms; t += 11) Frame1(); }
    // Takes the head and both hands along by `way` in `ms`.
    void Carry(core::Vec3 way, unsigned ms) {
        const unsigned frames = ms / 11;
        for (unsigned i = 0; i < frames; ++i) {
            const auto part = way * (1.f / static_cast<float>(frames));
            head = head + part;
            for (auto& grip : grips) grip.position = grip.position + part;
            Frame1();
        }
    }
};

const core::Quat kThumbUp = core::FromAxes({1, 0, 0}, {0, 0, 1}, {0, -1, 0});

// The canteen goes from the body to the mouth in a closed hand, and the game drinks.
void Canteen() {
#ifdef DS2VR_WITH_REPLAYS
// The closed left hand goes to the mouth twice, as he showed it (../core/recorded_drink.h), and the game drinks.
    constexpr const char* kWith = R"({"ok": true, "fresh": true, "carried": true, "walks": true, "drinks": false, "water": )";
    const auto play = [](Rig& p) {
        unsigned ms = 0;
        for (std::size_t i = 1; i < kRecordedDrink.size(); ++i) {
            const auto &a = kRecordedDrink[i - 1], &b = kRecordedDrink[i];
            for (; ms <= b.ms; ms += 11) {
                const float part = static_cast<float>(ms - a.ms) / static_cast<float>(b.ms - a.ms);
                const auto between = [&](float x, float y) { return x + (y - x) * part; };
                p.pitch = between(a.up, b.up) * std::numbers::pi_v<float> / 180;
                p.head.y = between(a.eyes, b.eyes);
                for (std::size_t side = 0; side < 2; ++side) {
                    const auto &from = side ? a.right : a.left, &to = side ? b.right : b.left;
                    p.grips[side].position = p.head + core::Vec3{between(from[0], to[0]), between(from[1], to[1]), between(from[2], to[2])} * .01f;
                }
                p.Frame1();
            }
        }
    };
    for (const bool water : {true, false}) {
        for (const float walks : {0.f, 1.f}) {
            Rig p;
            p.canteen = std::string(kWith) + (water ? "40" : "0") + "}";
            p.looks = 0;
            p.Close(0, 1);
            p.c.input.left.stick_y = walks;
            p.Run(300);
            Check(!p.looks, "a hand that hangs asks the game nothing");
            p.Clear();
            play(p);
            Check(!p.all, "no button goes down for it");
            Check(p.looks > 5 && p.looks < 40, "the game says what is in the canteen between the two");
            Check(!!p.drinks == water, water ? "the second time at the mouth drinks, on the walk too" : "from an empty one nothing comes");
            Check(p.feed.canteen_dry(p.tick) != water, "and he is told that it is empty");
            Check(p.noted.find("once more and he drinks") != p.noted.npos, "the log has the first time");
            Check((p.noted.find("there is no water in it") != p.noted.npos) != water, "and why there was no second");
            p.Clear();
            p.Close(0, 1, 1);
            p.Run(100);
            Check(!!p.pulled[0] != water, "the hand with the canteen holds no strap");
        }
    }
    const auto none = [&](const char* why, auto change) {
        Rig p;
        p.canteen = std::string(kWith) + "40}";
        p.Close(0, 1);
        change(p);
        p.Run(300);
        play(p);
        Check(!p.drinks, why);
        return p.noted;
    };
    none("an open hand drinks nothing", [](Rig& p) { p.Close(0, 0); });
    none("nor do two fists", [](Rig& p) { p.Close(1, 1); });
    Check(none("nor a hand with a gun out", [](Rig& p) { p.game.armed = true; }).empty(), "which leaves no line");
    none("nor one with a piece of cargo", [](Rig& p) { p.uses = R"("cargo", "free")"; });
#endif
    // Chosen in the wheel: either hand takes it to the mouth, and none holds the breath there.
    for (const std::size_t side : {0, 1}) {
        Rig given;
        given.canteen = R"({"ok": true, "fresh": true, "carried": true, "walks": true, "drinks": false, "water": 40, "left": 0.5})";
        given.feed.GiveCanteen();
        given.Run(300);
        Check(!given.drinks, "hands that hang do not drink");
        const auto from = given.grips[side].position, to = given.head + core::Vec3{side ? .05f : -.05f, -.12f, -.19f};
        for (int i = 1; i <= 40; ++i) given.grips[side].position = from + (to - from) * (static_cast<float>(i) / 40), given.Frame1();
        given.Run(300);
        Check(given.drinks > 0 && !given.all, "the hand at the mouth does, and presses nothing");
    }
}

// A gun that is only carried jumps along. One that is aimed stays on the ground.
void Hop() {
    for (const auto& [gun, aimed] : {std::pair{false, false}, {true, false}, {true, true}}) {
        Rig p;
        p.game.armed = gun;
        p.Run(100);
        if (aimed) p.Close(1, 1);
        p.Run(100);
        p.Clear();
        p.Carry({0, -.12f, 0}, 250);
        for (int i = 1; i <= 20; ++i) {
            p.head.y += .006f;
            for (std::size_t side = 0; side < 2; ++side) p.Put(side, .2f, -.7f + .05f * static_cast<float>(i), -.2f);
            p.Frame1();
        }
        Check(!!(p.all & core::kPadA) != aimed, aimed ? "an aimed gun does not hop" : gun ? "a gun that is only carried hops along" : "bent knees and both arms up press the jump");
    }
}

// A hand on an edge pulls the body up, and the body that moves on it hops nowhere.
void AHandOnAnEdge() {
    for (const bool edge : {false, true}) {
        Rig p;
        if (edge) p.more += R"(, "ledge": [-0.2,-0.75,-0.2,1,0,0], "ledge_climb": false, "bare": true)";
        p.Run(100);
        p.Carry({0, -.12f, 0}, 250);
        for (std::size_t side = 0; side < 2; ++side) p.Put(side, .2f, -.7f, .2f);
        p.Frame1();
        p.Close(0, 1);
        p.Clear();
        for (int i = 1; i <= 20; ++i) {
            p.head.y += .006f;
            for (std::size_t side = 0; side < 2; ++side) p.Put(side, .2f, -.7f + .05f * static_cast<float>(i), .2f);
            p.Frame1();
        }
        Check(!!(p.all & core::kPadA) != edge, edge ? "a body on an edge does not hop" : "the same way up without one is the jump");
    }
}

void Dodge() {
    for (const int side : {-1, 1}) {
        Rig p;
        // As the player held them between two blows (run S026, 1672 s).
        const float half = std::acos(-.62f) / 2;
        for (std::size_t hand = 0; hand < 2; ++hand) p.Put(hand, .07f, -.16f, .14f, {std::sin(half), 0, 0, std::cos(half)}), p.Close(hand, 1, 1);
        p.Run(600);
        Check(p.triggers == std::pair{255, 255} && !(p.all & core::kPadA), "the forearms guard");
        p.Clear();
        p.Carry({.25f * static_cast<float>(side), 0, 0}, 220);
        p.Run(100);
        Check((p.all & core::kPadA) && p.stick == side * 32767, "a quick move to one side is the game's dodge to that side");
        Check(p.triggers == std::pair{255, 255}, "under the guard");
        p.Run(1500);
        p.Clear();
        p.Carry({.25f * static_cast<float>(-side), 0, 0}, 1500);
        Check(!(p.all & core::kPadA) && !p.stick, "a slow way back is none");
    }
}

void Signs() {
    Rig p;
    p.Put(1, .15f, -.2f, .4f, kThumbUp);
    p.Close(1, 1, 1);
    p.Clear();
    p.Run(1000);
    Check(!(p.all & core::kPadBack), "a thumb up calls nobody for help");
    Rig calls;
    for (std::size_t side = 0; side < 2; ++side) calls.Put(side, .085f, -.08f, .07f);
    calls.Clear();
    calls.Run(700);
    Check(!(calls.all & core::kPadBack), "both open hands at the mouth, as before a held breath, call nobody");
}

void Menu() {
    Rig p;
    const auto to_eyes = core::Vec3{0, .35f, .30f} * (1 / core::Length({0, .35f, .30f}));
    const core::Vec3 x = to_eyes * -1, y{-1, 0, 0};
    p.grips[0] = {core::FromAxes(x, y, core::Cross(x, y)), p.head + core::Vec3{.03f, -.35f, -.30f}};
    p.pitch = -std::atan2(.35f, .30f);
    const auto watch = core::WristPanel(p.grips[0]).position;
    const auto tip = [&](float gap) { p.grips[1] = {{}, watch + core::Vec3{gap, .10f, .03f}}; };
    p.Close(1, 1);
    tip(.3f);
    p.Clear();
    p.Run(400);
    Check(!p.all && !p.feed.TakeMenuTouch(), "a look at the watch opens no menu");
    tip(.02f);
    int touches = 0, pulses = 0;
    for (int i = 0; i < 200; ++i) {
        p.Run(11);
        touches += p.feed.TakeMenuTouch();
        pulses += p.feed.TakeTicks().right.amplitude > 0;
    }
    Check(touches == 1 && pulses == 1, "a finger on it asks for one, once, with a pulse");
    Check(!p.all, "and leaves the press to the menu button's");
    tip(.3f);
    p.Run(400);
    p.feed.SetWheel(true, 0);
    tip(.02f);
    p.Run(600);
    Check(!p.feed.TakeMenuTouch(), "the finger that points at the open wheel asks for no menu");
}

// At a place of his room the head is his and nothing else is, but the watch asks for the game's menu there too: the terminal.
void MenuInTheRoom() {
    const auto touches = [](core::MenuStick menu, float pitch, float squeeze) {
        Rig p;
        const auto to_eyes = core::Vec3{0, .35f, .30f} * (1 / core::Length({0, .35f, .30f}));
        const core::Vec3 x = to_eyes * -1, y{-1, 0, 0};
        p.grips[0] = {core::FromAxes(x, y, core::Cross(x, y)), p.head + core::Vec3{.03f, -.35f, -.30f}};
        p.pitch = pitch;
        p.Close(0, squeeze);
        const auto watch = core::WristPanel(p.grips[0]).position;
        p.feed.OnMenu(menu);
        p.grips[1] = {{}, watch + core::Vec3{.3f, .10f, .03f}};
        p.Run(400);
        p.feed.TakeMenuTouch();
        p.Clear();
        int told = 0;
        p.grips[1] = {{}, watch + core::Vec3{.03f, .10f, .03f}};
        for (int i = 0; i < 100; ++i) p.Run(11), told += p.feed.TakeMenuTouch();
        if (menu == core::MenuStick::Room && !squeeze) Check(!p.all, "the touch itself presses nothing");
        return told;
    };
    const float down = -std::atan2(.35f, .30f);
    Check(touches(core::MenuStick::Room, down, 0) == 1, "a finger on the watch asks for the terminal in the room, once");
    Check(!touches(core::MenuStick::Room, .2f, 0), "eyes on the room ask for nothing");
    Check(!touches(core::MenuStick::Room, down, 1), "nor does a closed left hand");
    Check(!touches(core::MenuStick::Other, down, 0), "and under a menu of the game the watch has another use");
}

// He sat in the truck with the back of the wrist 10 to 16 degrees off his eyes and the head 34 to 38 degrees off the watch, and passed
// an open hand over it for 234 to 334 ms, 2 to 4 cm from it (S015, 25:14 to 25:27 of the voice).
void MenuOnARide() {
    constexpr std::array<const char*, 3> kRides{
        R"(, "backpack": true, "board": false, "truck": true, "truck_handle": [0.27,-0.76,-0.25])",
        R"(, "backpack": true, "board": false, "motorcycle": true, "left_handle": [-0.31,-0.52,-0.42], "right_handle": [0.31,-0.52,-0.42])",
        R"(, "backpack": true, "board": true)"};
    for (const char* ride : kRides) {
        const auto touches = [&](auto change) {
            Rig p;
            p.more = ride;
            p.game.vehicle = true;
            p.uses = R"("busy", "busy")";
            p.Run(600);
            const auto to_eyes = core::Vec3{0, .32f, .28f} * (1 / core::Length({0, .32f, .28f}));
            const core::Vec3 x = to_eyes * -1, y{-1, 0, 0};
            p.grips[0] = {core::FromAxes(x, y, core::Cross(x, y)), p.head + core::Vec3{.03f, -.32f, -.28f}};
            p.pitch = -std::atan2(.32f, .28f) + 36 * 3.14159265f / 180;
            const auto watch = core::WristPanel(p.grips[0]).position;
            const auto tip = [&](float gap) { p.grips[1] = {{}, watch + core::Vec3{gap, .10f, .03f}}; };
            tip(.3f);
            change(p);
            p.Run(400);
            p.feed.TakeMenuTouch();
            int told = 0;
            const auto pass = [&](float gap, unsigned ms) {
                tip(gap);
                for (unsigned t = 0; t < ms; t += 11) p.Run(11), told += p.feed.TakeMenuTouch();
            };
            pass(.03f, 234);
            pass(.3f, 400);
            return told;
        };
        Check(touches([](Rig&) {}) == 1, "a finger on the watch asks for the menu on every ride");
        Check(!touches([](Rig& p) { p.Close(0, 1); }), "a left hand closed on the bar or the wheel drives");
        Check(!touches([](Rig& p) { p.Close(1, 0, .4f); }), "a finger on the throttle too");
        Check(!touches([](Rig& p) { p.pitch = .2f; }), "and eyes on the road ask for nothing");
    }
}

void Holster() {
    // Drawn at the hip and still there, the gun stays, also when the hand opens at once.
    Rig p;
    p.Put(1, .28f, -.8f, 0);
    p.Close(1, 1);
    p.Run(100);
    p.game.armed = true;
    p.Clear();
    p.Run(400);
    p.Close(1, 0);
    p.Run(400);
    Check(!(p.all & core::kPadRight), "a gun just drawn at the hip stays out when the hand opens");
    // Carried as he carries it, open, and lowered.
    p.Put(1, .15f, -.3f, .5f);
    p.Run(400);
    p.Lower();
    p.Run(2000);
    Check(!(p.all & core::kPadRight), "an arm that is lowered with the hand open keeps it");
    p.Close(1, 1);
    p.Run(300);
    Check(p.all & core::kPadRight, "one squeeze there puts it away");
    p.game.armed = false;
    p.Run(300);
    p.Clear();
    p.Run(3000);
    p.Close(1, 0);
    p.Run(1000);
    Check(!(p.all & core::kPadRight), "and the same closed hand does not draw it again");
}

// The hand takes the gun again at the same hip while the game still puts it away. The game hears of it once the hands are free.
void DrawAgain() {
    for (const unsigned busy : {0u, 300u, 1200u}) {
        Rig p;
        p.game.armed = true;
        p.Put(1, .15f, -.3f, .5f);
        p.Run(400);
        p.Put(1, .28f, -.8f, 0);
        p.Run(400);
        p.Close(1, 1);
        p.Run(300);
        p.Close(1, 0);
        p.Run(150);
        if (!busy) p.game.armed = false;
        p.Run(100);
        p.Clear();
        p.Close(1, 1);
        p.Frame1();
        for (int i = 1; i <= 25; ++i) p.Put(1, .28f, -.8f + .012f * static_cast<float>(i), .010f * static_cast<float>(i)), p.Frame1();
        if (busy) {
            p.Run(busy);
            Check(!(p.all & core::kPadRight), "nothing is asked for while the hands are not free");
            p.game.armed = false;
        }
        p.Run(100);
        Check(p.all & core::kPadRight, "the pull out of the hip draws the gun that was just put away");
        p.Run(300);
        p.Clear();
        p.Run(2000);
        Check(!(p.all & core::kPadRight), "once");
    }
}

// The right hand goes out open and closes there, while the game offers this.
int Reach(Rig& p, core::UseOffer offer, float ahead = .5f) {
    p.Put(1, .15f, -.3f, ahead);
    p.Clear();
    for (const float squeeze : {0.f, 1.f}) {
        p.Close(1, squeeze);
        for (int i = 0; i < 30; ++i) p.feed.SetUseOffer(offer), p.Frame1();
    }
    return p.all & core::kPadX;
}

void Use() {
    Rig p;
    Check(!Reach(p, core::UseOffer::None), "a hand that closes on nothing presses nothing");
    Check(Reach(p, core::UseOffer::Tap), "one that closes on what the game offers uses it");
    Check(!(p.all & ~core::kPadX & (core::kPadA | core::kPadB | core::kPadY)), "and presses nothing else");
    Check(!Reach(p, core::UseOffer::Tap, .2f), "a hand that is not stretched out leaves it");
    for (const auto* nearby : {"[false, true]", "[true, false]"}) {
        Rig beside;
        beside.game.nearby = nearby;
        Check(!Reach(beside, core::UseOffer::Tap), "beside a piece of cargo it takes the piece, and boards no truck");
    }
    // The word on the piece comes a moment after the hand has closed on it.
    Rig late;
    late.Put(1, .15f, -.3f, .5f);
    late.Clear();
    for (int i = 0; i < 30; ++i) late.feed.SetUseOffer(core::UseOffer::Tap), late.Frame1();
    late.Close(1, 1);
    for (int i = 0; i < 40; ++i) {
        if (i == 8) late.game.nearby = "[false, true]";
        late.feed.SetUseOffer(core::UseOffer::Tap);
        late.Frame1();
    }
    Check(!(late.all & core::kPadX), "nor beside one that the mod finds only then");
    Rig prompt;
    prompt.more += R"(, "offered": [false, true])";
    Check(!Reach(prompt, core::UseOffer::Tap), "nor while the game offers a piece to that hand");
    Rig full;
    full.uses = R"("cargo", "free")";
    Check(!Reach(full, core::UseOffer::Tap), "nor while the other hand carries something");
    Rig gun;
    gun.game.armed = true;
    Check(!Reach(gun, core::UseOffer::Tap), "nor with a gun out");
    // The edge is where the hand closes: that hand holds the edge.
    Rig edge;
    edge.more += R"(, "ledge": [0.15,-0.3,-0.5,1,0,0], "ledge_climb": false, "bare": true)";
    edge.Run(100);
    Check(!Reach(edge, core::UseOffer::Tap), "a hand that catches an edge uses nothing");
}

// The right hand is open, low and 45 cm out while he walks (issue 150). `felt`: which hands had a tick meanwhile, the left one in bit 0.
int Sweep(Rig& p, bool offered, float walks = 1, int* felt = nullptr) {
    p.c.input.left.stick_y = walks;
    p.Put(1, .45f, -.65f, .1f);
    p.Run(100);
    p.Clear();
    p.feed.TakeTicks();
    for (int i = 0; i < 60; ++i) {
        p.feed.SetCollects(offered);
        p.Frame1();
        const auto ticks = p.feed.TakeTicks();
        if (felt) *felt |= (ticks.left.amplitude > 0 ? 1 : 0) | (ticks.right.amplitude > 0 ? 2 : 0);
    }
    return p.all & core::kPadY;
}

void Collect() {
    Rig p;
    int felt = 0;
    Check(!Sweep(p, false, 1, &felt) && !felt, "where the game offers nothing the hand presses nothing and feels nothing");
    Check(Sweep(p, true, 1, &felt) && felt == 2, "what the game offers comes to the hand, and that hand alone feels it");
    Check(!(p.all & (core::kPadA | core::kPadB | core::kPadX)), "by the one button that collects");
    Rig stands;
    Check(!Sweep(stands, true, 0), "a hand that hangs out while he stands collects nothing");
    for (const auto* nearby : {"[false, true]", "[true, false]"}) {
        Rig cargo;
        cargo.game.nearby = nearby;
        Check(!Sweep(cargo, true), "beside a free piece of cargo, near either hand, the same button would take the piece");
    }
    Rig prompt;
    prompt.more += R"(, "offered": [true, false])";
    Check(!Sweep(prompt, true), "also when the game offers it to the other hand");
    Rig gun;
    gun.game.armed = true;
    Check(!Sweep(gun, true), "and with a gun out it is another button altogether");
    Rig full;
    full.uses = R"("cargo", "free")";
    Check(!Sweep(full, true), "a hand that carries something leaves it");
}

// The truck or the terminal takes the picture while the hand that closed on it is still closed (run S069, 001).
void StillClosed() {
    Rig p;
    Check(Reach(p, core::UseOffer::Tap), "the hand uses what is offered");
    p.game.ended = p.game.refused = "head";
    p.Clear();
    p.Run(600);
    Check(!(p.all & (core::kPadLeftShoulder | core::kPadRightShoulder)), "and turns no page of what comes up");
    p.Close(1, 0);
    p.Run(100);
    p.Close(1, 1);
    p.Run(100);
    Check(p.all & core::kPadRightShoulder, "until it closes again");
}

void PullStraps(Rig& p) {
    for (std::size_t side = 0; side < 2; ++side) p.Put(side, .18f, -.42f, .15f), p.Close(side, 1);
    p.Run(500);
    Check(!(p.all & core::kPadY), "hands that hold the straps leave the backpack on");
    for (int i = 1; i <= 20; ++i) {
        for (std::size_t side = 0; side < 2; ++side) p.Put(side, .18f + .01f * static_cast<float>(i), -.42f - .01f * static_cast<float>(i), .15f);
        p.Frame1();
    }
}

void Pack() {
    Rig falls;
    falls.more = R"(, "backpack": true, "unstable": true, "correction": "right")";
    PullStraps(falls);
    falls.Run(500);
    Check(!(falls.all & core::kPadY), "somebody who falls and pulls both straps keeps his backpack");
    Rig beside;
    beside.game.nearby = "[false, true]";
    PullStraps(beside);
    beside.Run(500);
    Check(!(beside.all & core::kPadY), "beside a free piece the held button would be the cargo menu");
    Rig p;
    PullStraps(p);
    p.Run(150);  // the arms have to stay open for a moment, and until then he holds the straps
    p.Clear();
    p.Run(500);
    Check((p.all & core::kPadY) && !p.pulled[0] && !p.pulled[1], "both straps off the shoulders hold the button for it, and no strap");
    p.more = R"(, "backpack": false)";
    p.Run(200);
    p.Clear();
    p.Run(200);
    Check(!(p.all & core::kPadY), "until the backpack is off");
}

// The hands that the arms' sample says are drawn on their straps, the left one in bit 0.
int OnStraps(const Rig& p) {
    const auto arms = Sent(p.game, "arms");
    const auto at = arms.find(" straps ");
    return at == std::string::npos ? 0 : arms[at + 8] - '0';
}

void StrapGloves() {
    const auto take = [](Rig& p) {
        p.Put(0, kStrapL.x, kStrapL.y, kStrapL.z), p.Put(1, kStrapR.x, kStrapR.y, kStrapR.z);
        p.Run(300);
        for (const std::size_t side : {0u, 1u}) p.Close(side, 1);
        p.Run(30);
        p.uses = R"("strap", "strap")";
        p.Run(100);
    };
    Rig p;
    take(p);
    Check(OnStraps(p) == 3, "both gloves are on the straps");
    p.Put(0, kAwayL.x, kAwayL.y, kAwayL.z), p.Put(1, kAwayR.x, kAwayR.y, kAwayR.z);
    p.Run(2000);
    Check(OnStraps(p) == 3 && !(p.all & core::kPadY), "and stay there wherever the hands go");
    p.Close(0, 0);
    p.uses = R"("free", "strap")";
    p.Run(30);
    Check(OnStraps(p) == 2, "until one opens");
    // The game asks for one strap by its own hint, and then the grip of that hand alone holds it. Otherwise it needs its pull.
    const auto one = [](Rig& p, std::size_t side) {
        p.Put(side, .11f, -.30f, .02f);
        p.Run(300);
        p.Clear();
        p.Close(side, 1);
        p.Run(200);
    };
    for (const std::size_t side : {0u, 1u}) {
        Rig still, falls;
        one(still, side);
        Check(OnStraps(still) == 1 << side && !still.pulled[side], "one hand on a strap holds it for him, and not yet for the game");
        falls.more = R"(, "backpack": true, "unstable": true)";
        falls.Run(100);
        one(falls, side);
        Check(OnStraps(falls) == 1 << side && falls.pulled[side] == 255 && !falls.pulled[1 - side], "unless he loses his balance");
        falls.uses = side ? R"("free", "strap")" : R"("strap", "free")";
        falls.more = R"(, "backpack": true)";
        falls.Run(1000);
        Check((side ? falls.triggers.second : falls.triggers.first) == 255, "and once he has it back, the strap is still held");
        falls.Close(side, 0);
        falls.Run(50);
        Check(falls.triggers == std::pair{0, 0}, "until the hand opens");
        Rig fallen;
        fallen.more = R"(, "backpack": true, "unstable": true)";
        fallen.Run(300);
        Check(!fallen.pulled[0] && !fallen.pulled[1], "somebody who falls with open hands holds none");
    }
    Rig off;
    take(off);
    for (int i = 1; i <= 20; ++i) {
        const float out = .02f * static_cast<float>(i);
        off.Put(0, .11f + out, -.33f, .05f), off.Put(1, .06f + out, -.32f, .03f);
        off.Frame1();
    }
    off.Run(300);
    Check((off.all & core::kPadY) && !OnStraps(off), "or both pull the backpack off, and then the gloves go with them");
    Rig fists;
    fists.uses = R"("strap", "strap")";
    for (const std::size_t side : {0u, 1u}) fists.Put(side, .14f, -.37f, .14f), fists.Close(side, 1, 1);
    fists.Run(500);
    Check(!OnStraps(fists), "fists before the body are the player's, also while the game says that they hold the straps");
    Rig gun;
    gun.game.armed = true;
    take(gun);
    Check(!OnStraps(gun), "and nobody holds a strap with a gun in his hand");
}

// Something holds him, and he shakes both closed hands as he did in S011.
void ShakesFree() {
#ifdef DS2VR_WITH_REPLAYS
    const auto shake = [](Rig& p, bool closed) {
        int presses = 0;
        bool down = false;
        const auto look = [&] {
            const bool now = Buttons(p.game) & core::kPadB;
            presses += now && !down;
            down = now;
        };
        for (const auto& row : kHisShake) {
            const auto at = [&](const std::array<int, 3>& cm) { return p.head + core::Vec3{static_cast<float>(cm[0]), static_cast<float>(cm[1]), static_cast<float>(cm[2])} * .01f; };
            p.grips = {core::Pose{{}, at(row.left)}, core::Pose{{}, at(row.right)}};
            for (const std::size_t side : {0u, 1u}) p.Close(side, closed ? 1.f : 0.f);
            for (int i = 0; i < 3; ++i) p.Frame1(), look();
        }
        for (int i = 0; i < 200; ++i) p.Frame1(), look();
        Check(!down, "nothing stays pressed");
        return presses;
    };
#endif
    for ([[maybe_unused]] const bool closed : {true, false}) {
#ifdef DS2VR_WITH_REPLAYS
        Rig held, free;
        Check(!shake(free, closed), "with nothing there his hands press nothing");
        held.more = R"(, "backpack": true, "clung": true)";
        Check(shake(held, closed) >= 12 && !OnStraps(held), "hands that shake press the button of the game's hint, as a thumb would");
#endif
        Rig turned;
        turned.more = R"(, "backpack": true, "clung": true)";
        turned.Run(2000);
        Check(!(turned.all & core::kPadB), "but not hands that do nothing");
#ifdef DS2VR_WITH_REPLAYS
        held.more = R"(, "backpack": true)";
        Check(!shake(held, closed), "and none once it has let go");
#endif
    }
}

void SpreadArms(Rig& p, float out = .62f, float up = -.2f) {
    for (std::size_t side = 0; side < 2; ++side) p.Put(side, out, up, .05f);
}

// The spread arms hold both straps, only while the game says that he loses his balance.
void ArmsOpen() {
    const std::string well = R"(, "backpack": true)", falls = R"(, "backpack": true, "lean": -0.6)", warned = R"(, "backpack": true, "unstable": true)";
    const auto both = std::pair{255, 255};
    for (const auto& word : {falls, warned}) {
        Rig p;
        SpreadArms(p);
        p.Run(2000);
        Check(!p.all && p.pulled == std::array{0, 0}, "somebody who stretches does nothing");
        p.more = word;
        p.Run(300);
        Check(p.triggers == both && p.feed.arms_open(), "who loses his balance with his arms spread holds both straps");
        SpreadArms(p, .40f, -.45f);
        p.Run(300);
        Check(p.triggers == both, "also when they waver");
        p.Lower();
        p.Run(50);
        Check(p.triggers == std::pair{0, 0} && !p.feed.arms_open(), "and lets go as they come down");
        p.Run(500);
        SpreadArms(p);
        p.Run(400);
        // Held straps end the game's word. His arms were out for five seconds and held them five times (24 December, voice 36:51).
        p.more = well;
        p.Run(5000);
        Check(p.triggers == both && p.feed.arms_open(), "standing well again, he holds them for as long as his arms are out");
        p.Lower();
        p.Run(50);
        Check(p.triggers == std::pair{0, 0} && !p.feed.arms_open(), "and no longer than that");
        p.Clear();
        SpreadArms(p);
        p.Run(1000);
        Check(p.pulled == std::array{0, 0} && !p.all, "spread again while he stands well they do nothing");
    }
    const auto quiet = [&](const char* why, auto change) {
        Rig p;
        p.more = falls;
        change(p);
        p.Run(800);
        Check(p.pulled == std::array{0, 0}, why);
    };
    quiet("arms that hang are not spread", [](Rig&) {});
    quiet("nor one arm alone", [](Rig& p) { p.Put(1, .62f, -.2f, .05f); });
    quiet("nor arms thrown up", [](Rig& p) { SpreadArms(p, .5f, .3f); });
    quiet("nor arms held out ahead", [](Rig& p) { for (std::size_t side = 0; side < 2; ++side) p.Put(side, .46f, -.2f, .5f); });
    quiet("nor hands as far out as his ever were in play", [](Rig& p) { SpreadArms(p, .35f, -.2f); });
    quiet("with a gun out the triggers are the gun's", [](Rig& p) { p.game.armed = true; SpreadArms(p); });
    quiet("no backpack, no straps", [](Rig& p) { p.more = R"(, "backpack": false, "lean": 0.9)"; SpreadArms(p); });
    // The backpack comes off by the same way of the arms, and stays on while the load pulls.
    Rig pack;
    pack.more = falls;
    PullStraps(pack);
    pack.Run(500);
    Check(!(pack.all & core::kPadY), "straps pulled wide off balance leave the backpack on");
    Rig off;
    PullStraps(off);
    off.Run(150);
    Check(off.all & core::kPadY, "the backpack is coming off");
    SpreadArms(off);
    off.more = falls;
    off.Clear();
    off.Run(500);
    Check((off.all & core::kPadY) && off.pulled == std::array{0, 0}, "and arms that take it off hold no strap");
}

// The load pulls to one side: the hands press nothing for it, and the feed says which side to shake.
void Pulled() {
    Rig p;
    Check(!p.feed.lean(p.tick).side(), "standing well there is no side");
    p.more = R"(, "backpack": true, "lean": 0.8)";
    p.Run(100);
    Check(p.feed.lean(p.tick).side() == 1 && !p.all && p.pulled == std::array{0, 0}, "the right side pulls");
    p.feed.Hold(true);
    Check(!p.feed.lean(p.tick).side(), "an open panel is no place for it");
    p.feed.Hold(false);
    p.game.vehicle = true;
    p.Run(500);
    Check(!p.feed.lean(p.tick).side(), "nor a vehicle");
}

// None of it counts in a vehicle, and hands that hang never press anything.
void Riding() {
    Rig p;
    p.game.vehicle = true;
    p.Run(500);
    p.Clear();
    for (std::size_t side = 0; side < 2; ++side) p.Put(side, .085f, -.08f, .07f);
    p.Run(800);
    p.Lower();
    p.Put(1, .15f, -.2f, .4f, kThumbUp);
    p.Close(1, 1);
    p.Run(800);
    Check(!(p.all & (core::kPadBack | core::kPadStart)), "a driver gives no signs");
}

// What the wheel's Actions ask for: the game's own button for its time, on foot, and never left over for later.
void ActionOfTheWheel() {
    Rig p;
    p.feed.PressAction({core::kPadBack, 300});
    p.Run(100);
    Check(p.all == core::kPadBack, "the button of the action goes down, and no other");
    p.Run(250);
    p.Clear();
    p.Run(500);
    Check(!p.all, "and up again by itself");
    p.feed.PressAction({});
    p.Run(300);
    Check(!p.all, "an action with no confirmed button presses none");

    Rig rides;
    rides.game.vehicle = true;
    rides.Run(600);
    rides.Clear();
    rides.feed.PressAction({core::kPadBack, 300});
    rides.Run(600);
    rides.game.vehicle = false;
    rides.Run(600);
    Check(!(rides.all & core::kPadBack), "on a ride it is forgotten, not kept for the walk after it");
}

}  // namespace

int main() {
    ActionOfTheWheel();
    Hop();
    Canteen();
    AHandOnAnEdge();
    Dodge();
    Signs();
    Menu();
    MenuOnARide();
    MenuInTheRoom();
    Holster();
    DrawAgain();
    Use();
    StillClosed();
    Collect();
    Pack();
    StrapGloves();
    ShakesFree();
    ArmsOpen();
    Pulled();
    Riding();
    std::puts("body moves: ok");
}
