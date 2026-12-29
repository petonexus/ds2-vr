// From raised forearms to the two triggers that the game guards with, and back to nothing.
#include "body_fixture.h"

#include <numbers>

namespace {

constexpr auto kFree = R"("free", "free")", kStraps = R"("strap", "strap")", kBusy = R"("busy", "busy")";

struct Shield {
    Game game;
    std::string hands = kFree, more = R"(, "backpack": true)", whole;  // `whole` takes the place of the reply to the arms
    std::string fists = R"({"ok": true, "reach": false, "fighting": false, "touches": [0, 0]})";
    xr::BodyFeed feed{[this](const std::string& request) {
        if (request.starts_with("fists")) return fists;
        if (!request.starts_with("arms sample")) return game.Reply(request);
        game.requests.push_back(request);
        if (!whole.empty()) return whole;
        return R"({"ok": true, "near": )" + game.nearby + R"(, "weapon": )" + (game.armed ? "true" : "false") +
               R"(, "aim": false, "vehicle": )" + (game.vehicle.value_or(false) ? "true" : "false") + more + R"(, "hands": [)" + hands + "]}";
    }};
    xr::ControllerFrame c;
    std::uint64_t tick = 100;
    std::pair<int, int> triggers{};

    Shield() {
        c.focused = true;
        c.input.left = c.input.right = {.active = true};
        Lower();
        std::string why;
        Check(feed.Begin(100, 600000, why), "take the pad for a shield");
        Run(20);
        Check(triggers == std::pair{0, 0}, "arms that hang press nothing");
    }
    // Metres from the eyes, and how much of the forearm points up with the thumb on top.
    static xr::HandPose Hand(float across, float up, float front, float upright) {
        const float half = std::acos(-upright) / 2;
        return {true, true, {{std::sin(half), 0, 0, std::cos(half)}, {across, 1.7f + up, -front}}};
    }
    void Lower() {
        for (auto* hand : {&c.input.left, &c.input.right}) hand->squeeze = hand->trigger = 0;
        c.pose.left.grip = Hand(-.20f, -.50f, .13f, -.25f);
        c.pose.right.grip = Hand(.20f, -.50f, .13f, -.25f);
    }
    // As the player held them between two blows (run S026, 1672 s). The fists are just closed: the guard's triggers are
    // full, and those that the fingers press by themselves are not (see Run).
    void Raise() {
        for (auto* hand : {&c.input.left, &c.input.right}) hand->squeeze = hand->trigger = .6f;
        c.pose.left.grip = Hand(-.07f, -.15f, .12f, .62f);
        c.pose.right.grip = Hand(.08f, -.17f, .15f, .65f);
    }
    void Run(int frames) {
        for (int i = 0; i < frames; ++i) {
            game.requests.clear();
            feed.Send(Frame(tick += 14), c);
            triggers = Triggers(game);
            for (auto* trigger : {&triggers.first, &triggers.second}) if (*trigger != 255) *trigger = 0;
        }
    }
    bool Guards(int left = 255, int right = 255) const { return triggers == std::pair{left, right}; }
};

void Open() {
    Shield p;
    p.Raise();
    p.Run(3);
    Check(p.Guards(0, 0), "arms on their way up press nothing yet");
    p.Run(10);
    Check(p.Guards(), "both fists before the face hold both triggers");
    for (const auto hands : {kStraps, kBusy}) {
        p.hands = hands;
        p.Run(100);
        Check(p.Guards(), "and go on while the game calls its own guard a strap or a busy hand");
    }
    p.Lower();
    p.Run(16);
    Check(p.Guards(0, 0), "arms that go down let both go");
    p.hands = kBusy;
    p.Raise();
    p.Run(60);
    Check(p.Guards(0, 0), "hands the game keeps busy with something else are not taken over");
    p.hands = kFree;
    p.Run(1);
    Check(p.Guards(), "but guard in the frame that frees them");
    Shield bare;
    bare.more = R"(, "backpack": false)";
    bare.Raise();
    bare.Run(12);
    Check(bare.Guards(), "a player without a backpack may guard as well");
}

void OneHand() {
    for (const bool left : {true, false}) {
        Shield p;
        p.hands = left ? R"("free", "cargo")" : R"("cargo", "free")";
        p.Run(3);
        p.Raise();
        auto& loaded = left ? p.c.pose.right.grip : p.c.pose.left.grip;
        loaded = Shield::Hand(left ? .18f : -.18f, -.38f, .25f, -.2f);
        p.Run(14);
        Check(left ? p.Guards(255, 0) : p.Guards(0, 255), "the free arm guards and the piece stays in the other hand");
        Shield beside;
        beside.game.nearby = left ? "[true, false]" : "[false, true]";
        beside.Raise();
        beside.Run(14);
        Check(left ? beside.Guards(0, 255) : beside.Guards(255, 0), "a trigger beside a free piece would take it, so it stays up");
    }
}

void Refused() {
    const auto never = [](const char* what, const std::function<void(Shield&)>& change) {
        Shield before, during;
        change(before);
        before.Raise();
        before.Run(40);
        Check(before.Guards(0, 0), what);
        during.Raise();
        during.Run(14);
        Check(during.Guards(), "guard first");
        change(during);
        during.Run(1);
        Check(during.Guards(0, 0), what);
        during.Run(40);
        Check(during.Guards(0, 0), what);
    };
    never("a weapon in the hand is not fired by the arms", [](Shield& p) { p.game.armed = true; });
    never("nor is a pedal pressed", [](Shield& p) { p.game.vehicle = true; });
    never("nor a ladder let go", [](Shield& p) { p.more += R"(, "ladder": true)"; });
    never("nor a rope", [](Shield& p) { p.more += R"(, "rope": true)"; });
    never("nor a zipline", [](Shield& p) { p.more += R"(, "zipline": true)"; });
    never("nor a piece taken that is on its way", [](Shield& p) { p.more += R"(, "cargo_pending": true)"; });
    never("the panel keeps the controls", [](Shield& p) { p.feed.Hold(true); });
    never("a menu gets no guard", [](Shield& p) { p.feed.OnMenu(core::MenuStick::List); });
    never("a program without focus presses nothing", [](Shield& p) { p.c.focused = false; });
    never("an action the game does not name is not a guard", [](Shield& p) {
        p.whole = R"({"ok": true, "near": [false, false], "weapon": false, "hands": ["free", "free"]})";
    });
}

// Beside a loose piece the game does not guard: the trigger held takes the piece, wherever the hand is.
void Offered() {
    for (const auto offered : {std::pair{true, true}, {true, false}, {false, true}}) {
        Shield p;
        p.Raise();
        p.Run(14);
        Check(p.Guards(), "guard away from any cargo");
        const auto word = [](bool on) { return on ? "true" : "false"; };
        p.more = std::string(R"(, "backpack": true, "offered": [)") + word(offered.first) + ", " + word(offered.second) + "]";
        p.Run(1);
        Check(p.Guards(offered.first ? 0 : 255, offered.second ? 0 : 255), "raised arms take no cargo off the ground");
        p.more = R"(, "backpack": true)";
        p.Run(1);
        Check(p.Guards(), "and guard again once it is out of reach");
    }
}

// Gestures that began before the arms came up.
void Begun() {
    Shield mouth;
    const auto breathe = [&](int frames) {
        for (int i = 0; i < frames; ++i) mouth.feed.SetBreathOpen(true), mouth.Run(1);
        return (Buttons(mouth.game) & core::kPadRightShoulder) != 0;
    };
    mouth.c.pose.left.grip = Shield::Hand(-.02f, -.10f, .10f, .60f);
    breathe(10);
    mouth.c.input.left.squeeze = 1;
    Check(breathe(40), "a fist at the mouth holds the breath");
    mouth.c.pose.right.grip = Shield::Hand(.08f, -.17f, .15f, .65f);
    Check(breathe(40) && mouth.Guards(0, 0), "and goes on when the other arm comes up");

    // Hands that come up open and close there, one a little before the other.
    for (const bool left_first : {false, true}) {
        for (const int apart : {0, 5, 15}) {
            Shield late;
            const auto run = [&](int frames) { for (int i = 0; i < frames; ++i) late.feed.SetBreathOpen(true), late.Run(1); };
            const auto close = [&](bool left) { auto& hand = left ? late.c.input.left : late.c.input.right; hand.squeeze = hand.trigger = .6f; };
            late.c.pose.left.grip = Shield::Hand(-.07f, -.12f, .10f, .62f);
            late.c.pose.right.grip = Shield::Hand(.07f, -.12f, .10f, .65f);
            run(20);
            close(left_first);
            run(apart);
            close(!left_first);
            run(14);
            Check(late.Guards(), "fists that close before the mouth guard and hold no breath");
        }
    }

    Shield menu;
    menu.Raise();
    menu.Run(14);
    menu.c.input.left.menu = true;
    menu.Run(1);
    Check(menu.Guards(0, 0), "the menu button is pressed with no trigger beside it");
}

void Lost() {
    for (const bool right : {false, true}) {
        Shield p;
        p.Raise();
        p.Run(14);
        p.hands = kStraps;
        auto& hand = right ? p.c.pose.right.grip : p.c.pose.left.grip;
        hand.tracked = hand.valid = false;
        p.hands = right ? R"("strap", "unknown")" : R"("unknown", "strap")";
        for (int i = 0; i < 18; ++i) {
            p.Run(1);
            Check(p.Guards(), "a hand out of sight for a quarter of a second goes on guarding");
        }
        p.Run(40);
        Check(p.Guards(0, 0), "one that stays away ends it");
    }
    Shield silent;
    silent.Raise();
    silent.Run(14);
    silent.whole = R"({"ok": false, "why": "busy"})";
    silent.Run(8);
    Check(silent.Guards(), "a game that answers late keeps the guard");
    silent.Run(20);
    Check(silent.Guards(0, 0), "one that does not answer ends it");
}

// The game's own dodge is its jump button while it guards. Afterwards every control has to be the player's again.
void Dodge() {
    Shield p;
    p.Raise();
    p.Run(14);
    p.hands = kStraps;
    p.c.input.left.stick_x = 1;
    p.c.input.right.stick_click = true;
    bool jumped = false;
    for (int i = 0; i < 6; ++i) {
        p.Run(1);
        const bool jump = Buttons(p.game) & core::kPadA;
        jumped |= jump;
        Check(!jump || p.Guards(), "the jump goes out under both triggers, which makes it a dodge");
    }
    Check(jumped, "the stick's click is the jump");
    p.c.input.right.stick_click = false;
    p.c.input.left.stick_x = 0;
    p.hands = kBusy;  // the step itself
    p.Run(40);
    Check(p.Guards() && !(Buttons(p.game) & core::kPadA), "the arms still guard after the step, and the jump is over");
    p.Lower();
    p.Run(20);
    p.hands = kFree;
    p.c.input.left.stick_y = 1;
    p.Run(5);
    Check(p.Guards(0, 0) && !Buttons(p.game), "with the arms down nothing stays pressed");
    p.c.input.right.stick_click = true;
    int plain = 0;
    for (int i = 0; i < 6; ++i) {
        p.Run(1);
        plain += (Buttons(p.game) & core::kPadA) && p.Guards(0, 0);
    }
    Check(plain > 0, "and the next jump is a jump");
}

void Blow() {
    Shield p;
    p.fists = R"({"ok": true, "reach": true, "fighting": false, "touches": [0, 0]})";
    const auto fist = [&](float reach) { p.c.pose.right.grip = Shield::Hand(.12f, -.20f, .16f + reach, .55f); };
    p.Raise();
    fist(0);
    p.Run(14);
    Check(p.Guards(), "guard before the blow");
    p.hands = kStraps;
    p.c.input.right.squeeze = 1;
    p.Run(20);
    Check(p.Guards(), "a fist that only stands there guards");
    int struck = 0;
    for (int i = 1; i <= 24; ++i) {
        fist(.035f * std::min(i, 24 - i));
        p.Run(1);
        if (p.triggers == std::pair{0, 0}) p.hands = kFree;  // the game frees the hands once the triggers are up
        if (Buttons(p.game) & core::kPadB) ++struck, Check(p.Guards(0, 0), "no trigger spoils the blow");
    }
    Check(struck > 0, "a blow out of the guard is struck");
    fist(0);
    p.Run(80);
    Check(p.Guards(), "and the arms guard again after it");
}

// A crate in one hand strikes, also while the other arm shields. The game calls the shielding hand a strap, or busy without
// a backpack, and takes no blow until that hand is free.
void Crate() {
    for (const std::string taken : {"", R"("strap", "cargo")", R"("busy", "cargo")"}) {
        const bool shield = !taken.empty();
        for (const int slow : {0, 4}) {  // frames that the game takes to free the hand
            Shield p;
            p.fists = R"({"ok": true, "reach": true, "fighting": false, "touches": [0, 0]})";
            p.more = R"(, "backpack": true, "held_piece": [null, "77"])";
            p.hands = R"("free", "cargo")";
            const auto crate = [&](float reach) { p.c.pose.right.grip = Shield::Hand(.12f, -.30f, .14f + reach, .1f); };
            p.c.input.right.squeeze = 1;
            crate(0);
            if (shield) p.c.pose.left.grip = Shield::Hand(-.07f, -.15f, .12f, .62f);
            int freed = 0, struck = 0;
            const auto frame = [&] {
                p.Run(1);
                freed = p.triggers.first ? 0 : freed + 1;
                p.hands = !shield || freed > slow ? R"("free", "cargo")" : taken;
                if (Buttons(p.game) & core::kPadB) ++struck, Check(p.Guards(0, 0), "no trigger spoils the blow with a crate");
            };
            for (int i = 0; i < 30; ++i) frame();
            Check(p.Guards(shield ? 255 : 0, 0) && !struck, "the free arm shields beside the crate");
            for (int i = 1; i <= 24; ++i) crate(.035f * std::min(i, 24 - i)), frame();
            Check(struck > 0, shield ? "a crate strikes out of the guard" : "a crate strikes");
            crate(0);
            for (int i = 0; i < 80; ++i) frame();
            Check(p.Guards(shield ? 255 : 0, 0), "and the free arm shields again after it");
        }
    }
}

}  // namespace

int main() {
    Open();
    OneHand();
    Refused();
    Offered();
    Begun();
    Lost();
    Dodge();
    Blow();
    Crate();
    std::puts("forearm guard feed: ok");
}
