// Bare hands strike from a fist, and the game decides what it hits.
#include "body_fixture.h"

namespace {

void Punches() {
    Game game;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame c;
    c.focused = true;
    c.input.left = c.input.right = {.active = true};
    c.pose.left.grip = {true, true, {{}, {-0.22f, 1.33f, -0.2f}}};
    c.pose.right.grip = {true, true, {{}, {0.22f, 1.42f, -0.16f}}};
    std::string why;
    Check(feed.Begin(100, 60000, why), "take the pad for a punch");
    std::uint64_t tick = 100;
    int triggers_down = 0;  // pad samples that carried B and a trigger
    const auto push = [&](float reach) {
        c.pose.right.grip.pose.position.z = -0.16f - reach;
        game.requests.clear();
        feed.Send(Frame(tick += 20), c);
        const bool b = (Buttons(game) & core::kPadB) != 0;
        if (b && (Triggers(game).first || Triggers(game).second)) ++triggers_down;
        return b;
    };
    const auto attack = [&] {
        c.input.right.squeeze = 0;
        for (int i = 0; i < 35; ++i) Check(!push(0), "no strike on approach");
        c.input.right.squeeze = 1;
        for (int i = 0; i < 8; ++i) Check(!push(0), "a closed hand alone does nothing");
        int down = 0;
        for (int i = 1; i <= 8; ++i) down += push(i * 0.05f);
        for (int i = 0; i < 15; ++i) down += push(0.4f);
        return down;
    };
    Check(!attack(), "wait for confirmed free hands");
    game.empty_hands = true;
    const auto frames = attack();
    Check(frames >= 3 && frames <= 6, "one short melee press from a guarded forward motion");
    game.nearby = "[false, true]";
    Check(!attack(), "never strike at cargo");
    game.nearby = "[false, false]";
    game.armed = true;
    Check(!attack(), "never strike with a weapon drawn");
    game.armed = false;
    game.vehicle = true;
    Check(!attack(), "never strike on board");
    game.vehicle = false;
    feed.Hold(true);
    Check(!attack(), "no strike through the panel");
    feed.Hold(false);
    // A real fist closes the index on the strap trigger. The game calls that a hand on a strap until the trigger is let go.
    c.input.left.trigger = 0.8f;
    c.input.right.trigger = 0.8f;
    game.strap_replies = 3;
    feed.Hold(false);
    triggers_down = 0;
    const auto fist = attack();
    Check(fist >= 1 && fist <= 6 && triggers_down == 0, "a fist with the index closed strikes once the game frees the hands, with no trigger down");
    game.strap_replies = 1000;
    Check(!attack(), "a hand that stays on the strap for the whole wait never strikes");
    game.strap_replies = 0;
    c.input.left.trigger = c.input.right.trigger = 0;
    c.input.left.stick_x = 0.5f;
    Check(attack() >= 1, "walking with the left stick does not stop a punch");
    c.input.right.stick_x = 0.5f;
    Check(!attack(), "no attack while turning");
    c.input.right.stick_x = 0;
    c.input.left.stick_x = 0;
    c.focused = false;
    Check(!attack(), "no attack after loss of focus");
    c.focused = true;
    game.silent = true;
    Check(!attack(), "a stale report cannot grant a strike");
}

// The same feed with a game that knows its enemies, and everything his hands do near one that is no punch.
struct Fight {
    Game game;
    std::string fists = R"({"ok": true, "reach": true, "fighting": false, "touches": [0, 0]})", arms;
    std::vector<std::string> told;
    xr::BodyFeed feed{[this](const std::string& request) {
        if (request.starts_with("fists")) {
            told.push_back(request);
            return fists;
        }
        if (!arms.empty() && request.starts_with("arms sample")) {
            game.requests.push_back(request);
            return arms;
        }
        return game.Reply(request);
    }};
    xr::ControllerFrame c;
    std::uint64_t tick = 100;
    bool right = true, his = false;  // B is under his own thumb
    int b = 0, triggers = 0;

    Fight() {
        game.empty_hands = true;
        c.focused = true;
        c.input.left = c.input.right = {.active = true};
        c.input.left.trigger = c.input.right.trigger = 1;
        std::string why;
        Check(feed.Begin(100, 600000, why), "take the pad for a fight");
    }
    void Hand(float reach) {
        c.pose.left.grip = {true, true, {{}, {-.22f, 1.42f, -.16f - (right ? 0 : reach)}}};
        c.pose.right.grip = {true, true, {{}, {.22f, 1.42f, -.16f - (right ? reach : 0)}}};
        game.requests.clear();
        c.input.right.secondary = his;
        const auto said = std::ranges::count(told, core::kFistButton);
        feed.Send(Frame(tick += 14), c);
        const bool down = (Buttons(game) & core::kPadB) != 0;
        Check((std::ranges::count(told, core::kFistButton) > said) == (down && !his), "the game hears of each frame of B that is the mod's, and of none that is his");
        b += down;
        triggers += Triggers(game).first > 30 || Triggers(game).second > 30;
        Check(!down || his || !(Triggers(game).first || Triggers(game).second), "never the mod's B with a trigger");
    }
    // Gives how far out the fist was, in centimetres, when B went down, or 0.
    int Punch() {
        c.input.left.squeeze = c.input.right.squeeze = 1;
        b = triggers = 0;
        for (int i = 0; i < 30; ++i) Hand(0);
        Check(!b, "a fist on guard does nothing");
        int at = 0;
        for (int i = 1; i <= 12; ++i) {
            Hand(i * .035f);
            if (b && !at) at = static_cast<int>(i * 3.5f);
        }
        for (int i = 12; i-- > 0;) Hand(i * .035f);
        for (int i = 0; i < 30; ++i) Hand(0);
        return at;
    }
};

void HisButton() {
    Fight f;
    f.his = true;
    for (int i = 0; i < 30; ++i) f.Hand(0);
    Check(f.b > 0 && f.triggers > 20, "his own B is the game's, with his triggers beside it, and nobody says that it is for a blow");
}

void Enemies() {
    for (const bool right : {false, true}) {
        Fight f;
        f.right = right;
        const int early = f.Punch();
        Check(early > 0 && early <= 15, "before an enemy B goes down in the first 15 cm, with the index closed");
        Check(f.triggers > 20, "and while the fist only stood there the triggers were the player's");
        Check(std::ranges::count(f.told, right ? "fists right" : "fists left") == 1, "and the game knows which hand to look at");
        f.fists = R"({"ok": true, "reach": false, "fighting": false, "touches": [0, 0]})";
        Check(f.Punch() >= 26, "with nobody in reach only the whole stroke strikes");
        f.fists = R"({"ok": true})";
        Check(f.Punch() >= 26, "without an answer the whole stroke strikes, as before");
        f.fists = "";
        Check(f.Punch() >= 26, "nor does silence break it");
    }
}

// With the stick pushed the game begins another move for the same button, and looks for nobody at the fist.
void StandsForIt() {
    const auto stick = [](const Game& game) {
        std::istringstream words(Sent(game, "pad xr"));
        std::string word;
        for (int count = 1; words >> word; ++count)
            if (count == 7) return std::stoi(word);
        return 0;
    };
    for (const int busy : {0, 6}) {  // replies that still have a hand on a strap once the triggers are let go
        Fight f;
        f.c.input.left.squeeze = f.c.input.right.squeeze = 1;
        f.c.input.left.stick_y = 1;
        for (int i = 0; i < 30; ++i) f.Hand(0);
        Check(stick(f.game) > 30000, "he runs, with a fist on guard");
        f.game.strap_replies = busy;
        int still = 0, down = 0, after = 0;
        for (int i = 1; i <= 60; ++i) {
            f.Hand(std::min(i, 12) * .035f);
            const bool b = (Buttons(f.game) & core::kPadB) != 0;
            const int pushed = stick(f.game);
            down += b;
            Check(!b || !pushed, "no B with the stick pushed");
            still += !pushed;
            after = pushed;
        }
        Check(down > 0 && after > 30000, "the blow, and then he runs on");
        Check(still * 14 <= 90 + 3 * 14 + std::max(3, busy) * 14, "a tenth of a second, once the game has seen the stick and its hands are free");
    }
}

void NotNow() {
    Fight f;
    Check(f.Punch() > 0, "the punch that all of these are not");
    const auto never = [&](const char* why, auto&& set, auto&& back) {
        set();
        Check(!f.Punch() && !f.b, why);
        back();
        f.Punch();
        Check(f.Punch() > 0, "and it comes back afterwards");
    };
    never("a gun in the hand, or one that reloads", [&] { f.game.armed = true; }, [&] { f.game.armed = false; });
    never("cargo near the hand", [&] { f.game.nearby = "[false, true]"; }, [&] { f.game.nearby = "[false, false]"; });
    never("the truck and its wheel", [&] { f.game.vehicle = true; }, [&] { f.game.vehicle = false; });
    never("the wrist menu or a panel", [&] { f.feed.Hold(true); }, [&] { f.feed.Hold(false); });
    never("a menu of the game", [&] { f.feed.OnMenu(core::MenuStick::List); }, [&] { f.feed.OnMenu(core::MenuStick::Analog); });
    never("turning with the stick", [&] { f.c.input.right.stick_x = .5f; }, [&] { f.c.input.right.stick_x = 0; });
    never("a headset that went away", [&] { f.c.focused = false; }, [&] { f.c.focused = true; });
    const std::string on_foot = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false)";
    for (const char* busy : {R"(, "ladder": true, "bare": true})", R"(, "rope": true, "bare": true})", R"(, "zipline": true, "bare": true})",
                             R"(, "cargo_pending": true, "bare": true})", R"(, "hands": ["cargo", "free"]})", R"(, "hands": ["free", "busy"]})",
                             R"(, "hands": ["unknown", "unknown"]})"})
        never("climbing, or something in a hand", [&] { f.arms = on_foot + busy; }, [&] { f.arms.clear(); });
}

void Feels() {
    Fight f;
    f.Punch();
    f.feed.TakeTicks();
    f.fists = R"({"ok": true, "reach": true, "fighting": true, "touches": [0, 1]})";
    f.Hand(.02f);
    const auto ticks = f.feed.TakeTicks();
    Check(ticks.right.amplitude >= .8f && ticks.left.amplitude == 0, "the hand that touched shakes");
    f.Hand(.03f);
    Check(f.feed.TakeTicks().right.amplitude == 0, "once");
}

// The right hand pulls a gun from the hip and points it at the enemy: up first, then out as far as a punch goes.
void Holster() {
    for (const char* fists : {R"({"ok": true, "reach": true, "fighting": false, "touches": [0, 0]})", R"({"ok": true})"})
        for (const float seconds : {.30f, .40f, .55f})
            for (const int step : {8, 11, 14}) {
                Fight f;
                f.fists = fists;
                f.c.input.left.trigger = f.c.input.right.trigger = 0;
                int drawn = 0;
                const auto hand = [&](float ahead, float up) {
                    f.c.pose.left.grip = {true, true, {{}, {-.22f, 1.0f, -.05f}}};
                    f.c.pose.right.grip = {true, true, {{}, {.24f, 1.05f + up, -.02f - ahead}}};
                    f.game.requests.clear();
                    f.feed.Send(Frame(f.tick += step), f.c);
                    f.b += (Buttons(f.game) & core::kPadB) != 0;
                    drawn += (Buttons(f.game) & core::kPadRight) != 0;
                };
                for (int i = 0; i < 40; ++i) hand(0, 0);
                f.c.input.right.squeeze = 1;
                for (int i = 0; i < 4; ++i) hand(0, 0);
                for (float t = 0; t <= seconds; t += step / 1000.f) {
                    const float u = t / seconds, turn = u * u * u * (10 + u * (6 * u - 15)) * 1.5707963f;
                    hand(.45f * (1 - std::cos(turn)), .37f * std::sin(turn));
                }
                for (int i = 0; i < 30; ++i) hand(.45f, .37f);
                Check(drawn >= 5, "the gun is drawn");
                Check(!f.b, "and the hand that draws it does not punch");
                f.c.input.left.trigger = f.c.input.right.trigger = 1;
                for (int i = 0; i < 40; ++i) f.Hand(0);
                Check(f.Punch() > 0, "a fist strikes again afterwards");
            }
}

// During the game's own blow its report says that both hands are busy.
void InTheBlow() {
    const std::string busy = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false, "hands": ["busy", "busy"]})";
    Fight f;
    Check(f.Punch() > 0, "the right hand begins");
    f.right = false;
    f.c.input.left.squeeze = f.c.input.right.squeeze = 1;
    for (int i = 1; i <= 6; ++i) f.Hand(i * .035f);
    f.arms = busy;
    f.fists = R"({"ok": true, "reach": true, "fighting": true, "touches": [1, 0]})";
    f.Hand(.21f);
    Check(f.feed.TakeTicks().left.amplitude >= .8f, "a touch is felt while the hands are busy with the blow");
    for (int i = 0; i < 40; ++i) f.Hand(0);
    f.right = true;
    f.b = 0;
    for (int i = 0; i < 4; ++i) f.Hand(0);
    for (int i = 1; i <= 12; ++i) f.Hand(i * .035f);
    Check(f.b > 0, "and the next punch goes on with the row");
    f.fists = R"({"ok": true, "reach": true, "fighting": false, "touches": [1, 0]})";
    for (int i = 0; i < 80; ++i) f.Hand(0);
    f.b = 0;
    for (int i = 1; i <= 12; ++i) f.Hand(i * .035f);
    Check(!f.b, "but hands that are busy with something else never strike");
}

}  // namespace

int main() {
    Punches();
    HisButton();
    Enemies();
    StandsForIt();
    NotNow();
    Feels();
    InTheBlow();
    Holster();
    return 0;
}
