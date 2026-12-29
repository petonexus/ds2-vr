// The native page can change before the previous in-world camera lease expires.
#include "body_fixture.h"

#include <limits>

namespace {
struct Rig {
    Game game;
    xr::BodyFeed feed{game.Ask()};
    xr::ControllerFrame hands;
    unsigned time = 1000;

    explicit Rig(bool world, core::MenuStick menu = core::MenuStick::List) {
        game.first_person = world;
        game.menu_open = !world;
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        hands.pose.left.grip = {true, true, {{}, {-.2f, 1.2f, -.4f}}};
        hands.pose.right.grip = {true, true, {{}, {.2f, 1.2f, -.4f}}};
        std::string why;
        Check(feed.Begin(time, 4000, why, true), "begin while navigating");
        if (!world) feed.OnMenu(menu);
        Step();
        Step();
        Check(feed.head_taken() == world, "start in the chosen world or menu");
    }
    void Step() {
        game.requests.clear();
        feed.Send(Frame(time), hands);
        time += 10;
    }
    bool Neutral() const { return Sent(game, "pad xr").ends_with(" 0 0 0 0") && !Buttons(game); }
};

bool LostBinding(int reason) {
    Rig r(false);
    auto& left = r.hands.input.left;
    left.stick_y = -1;
    r.Step();
    Check(Buttons(r.game) == core::kPadDown, "list moves down");
    const auto held = left;
    if (!reason) left.active = false;
    if (reason == 1) left.stick_inactive = true;
    left.stick_y = reason == 2 ? std::numeric_limits<float>::quiet_NaN() : reason == 3 ? -1.f : 0.f;
    if (reason == 3) left.stick_inactive = true;
    r.Step();
    bool ok = r.Neutral();
    left = held;
    r.Step();
    ok &= r.Neutral();
    left.stick_y = 0;
    r.Step();
    left.stick_y = 1;
    r.Step();
    ok &= Buttons(r.game) == core::kPadUp;
    if (!ok) std::fprintf(stderr, "synthetic zero rearmed the list, case %d\n", reason);
    return ok;
}

bool StillLeased() {
    Rig r(true);
    auto& left = r.hands.input.left;
    auto& right = r.hands.input.right;
    r.feed.OnMenu(core::MenuStick::List);
    r.Step();
    left.stick_y = -1;
    r.Step();
    const bool list = Buttons(r.game) == core::kPadDown && Sent(r.game, "pad xr").ends_with(" 0 0 0 0 2 0 0");
    left.stick_y = 0;
    r.Step();
    right.primary = true;
    r.Step();
    const bool select = Buttons(r.game) == core::kPadA;
    r.feed.OnMenu(core::MenuStick::Analog);
    r.feed.Return(r.time);
    r.Step();
    const bool quiet = r.Neutral();
    right.primary = false;
    r.Step();
    right.primary = true;
    r.Step();
    const bool world = Buttons(r.game) == core::kPadY;
    if (!list || !select || !quiet || !world)
        std::fprintf(stderr, "leased page list %d confirm %d return %d world %d\n", list, select, quiet, world);
    return list && select && quiet && world;
}

void MainMenu() {
    Rig r(false, core::MenuStick::Other);
    auto& left = r.hands.input.left;
    left.stick_y = .5f;
    r.Step();
    Check(Sent(r.game, "pad xr").ends_with(" 0 16384 0 0") && !Buttons(r.game),
          "the title receives a partial push with the hand down");
    left.stick_y = -1;
    r.Step();
    Check(Sent(r.game, "pad xr").ends_with(" 0 -32768 0 0") && !Buttons(r.game),
          "a full push down sends only the native axis, without a D-pad press");
    left.stick_y = 0;
    r.hands.input.right.primary = true;
    r.Step();
    Check(Buttons(r.game) == core::kPadA, "right A confirms without a direction");
}

void KeepAnalog() {
    for (const auto page : {core::MenuStick::TerminalMap, core::MenuStick::Other}) {
        Rig r(true);
        r.feed.OnMenu(page);
        r.Step();
        r.hands.input.left.stick_y = .5f;
        r.hands.input.right.stick_x = -1;
        r.Step();
        Check(Sent(r.game, "pad xr").ends_with(" 0 16384 -32768 0"),
              "the map and other pages keep analog movement without walking or turning");
        r.hands.input.left.stick_y = r.hands.input.right.stick_x = 0;
        r.Step();
        r.hands.input.left.secondary = true;
        r.Step();
        Check(Buttons(r.game) == core::kPadY, "a native Y is not a weapon gesture");
        r.hands.input.left.secondary = false;
        r.feed.OnMenu(core::MenuStick::Analog);
        r.feed.Return(r.time);
        r.Step();
        Check(r.Neutral(), "releasing Y on return does not draw equipment");
    }
}

bool LeavePan(int transition) {
    Rig r(true);
    auto& left = r.hands.input.left;
    r.feed.OnMenu(core::MenuStick::TerminalMap);
    r.Step();
    left.stick_y = 1;
    r.Step();
    Check(Sent(r.game, "pad xr").ends_with(" 0 32767 0 0"), "native map receives the pan");
    if (transition) {
        r.feed.OnMenu(core::MenuStick::Other);
        r.Step();
        Check(Sent(r.game, "pad xr").ends_with(" 0 32767 0 0"), "other native pages keep analog control");
    }
    if (transition == 2) left.stick_inactive = true;
    if (transition == 3) r.hands.pose.left.grip.tracked = false;
    r.feed.OnMenu(core::MenuStick::Analog);
    r.feed.Return(r.time);
    r.Step();
    bool ok = r.Neutral();
    left.stick_inactive = false;
    r.hands.pose.left.grip.tracked = true;
    left.stick_y = 0;
    left.stick_x = -1;
    r.Step();
    ok &= r.Neutral();
    left.stick_x = 0;
    r.Step();
    left.stick_y = 1;
    r.Step();
    ok &= Sent(r.game, "pad xr").ends_with(" 0 32767 0 0");
    if (!ok) std::fprintf(stderr, "map pan escaped into exploration, transition %d\n", transition);
    return ok;
}

bool StartWhilePanning(bool leased) {
    Rig r(leased);
    auto& left = r.hands.input.left;
    r.feed.OnMenu(core::MenuStick::TerminalMap);
    r.Step();
    left.stick_y = .4f;
    r.Step();
    Check(Sent(r.game, "pad xr").ends_with(" 0 13107 0 0"), "the map pans until Start");
    left.menu = true;
    r.Step();
    bool ok = Buttons(r.game) == core::kPadStart && Sent(r.game, "pad xr").ends_with(" 0 0 0 0 16 0 0");
    left.menu = false;
    // B2 048: native menu already empty, screen still up, before the next menu poll.
    for (int frame = 0; frame < 6; ++frame) {
        r.Step();
        ok &= r.Neutral();
    }
    r.feed.OnMenu(core::MenuStick::Other);
    r.Step();
    ok &= r.Neutral();
    left.stick_inactive = true;
    r.Step();
    left.stick_inactive = false;
    r.Step();
    ok &= r.Neutral();
    r.game.menu_open = false;
    r.feed.OnMenu(core::MenuStick::Analog);
    r.feed.Return(r.time);
    r.Step();
    ok &= r.Neutral();
    left.stick_y = 0;
    r.Step();
    left.stick_y = 1;
    r.Step();
    ok &= Sent(r.game, "pad xr").ends_with(" 0 32767 0 0");
    if (!ok) std::fprintf(stderr, "Start leaked the map pan during camera return, lease %d\n", leased);
    return ok;
}

void ListExit() {
    Rig r(false);
    auto& left = r.hands.input.left;
    left.stick_y = -1;
    r.Step();
    Check(Buttons(r.game) == core::kPadDown, "down in the order list");
    left.stick_y = -.22f;
    r.feed.OnMenu(core::MenuStick::Other);
    r.Step();
    Check(r.Neutral(), "releasing a list direction on an intervening page never starts analog movement");
    left.stick_y = 0;
    left.stick_inactive = true;
    r.Step();
    left.stick_inactive = false;
    left.stick_x = 1;
    r.game.menu_open = false;
    r.feed.OnMenu(core::MenuStick::Analog);
    r.feed.Return(r.time);
    r.Step();
    Check(r.Neutral(), "a missing input during the transition cannot rearm walking");
    left.stick_x = 0;
    r.Step();
    left.stick_y = 1;
    r.Step();
    Check(Sent(r.game, "pad xr").ends_with(" 0 32767 0 0"), "a fresh push walks");
}

bool NoFire() {
    Rig r(true);
    r.game.armed = r.game.aimed = true;
    r.game.firearm = R"(, "firearm": 37, "sight": true)";
    r.Step();
    r.Step();
    Check(r.feed.sight(), "gun raised in the world");
    r.feed.OnMenu(core::MenuStick::TerminalMap);
    r.Step();
    const bool map = r.Neutral() && !r.feed.sight();
    auto& right = r.hands.input.right;
    right.trigger = 1;
    r.Step();
    r.feed.OnMenu(core::MenuStick::Analog);
    r.feed.Return(r.time);
    r.Step();
    const bool quiet = Sent(r.game, "pad xr").ends_with(" 255 0");
    right.trigger = 0;
    r.Step();
    right.trigger = 1;
    r.Step();
    const bool fresh = Sent(r.game, "pad xr").ends_with(" 255 255");
    if (!map || !quiet || !fresh)
        std::fprintf(stderr, "weapon on map %d, return %d, fresh %d\n", map, quiet, fresh);
    return map && quiet && fresh;
}

// Start gives the camera back before the game sees it, and a vehicle comes apart only after three seconds of it.
bool HoldBothSticks() {
    Rig r(true);
    r.hands.input.left.stick_click = r.hands.input.right.stick_click = true;
    for (int i = 0; i < 25; ++i) r.Step();
    bool ok = Buttons(r.game) == core::kPadStart;
    r.game.ended = "head";
    r.game.first_person = false;
    for (int i = 0; i < 350; ++i) {
        r.Step();
        ok &= Buttons(r.game) == core::kPadStart;
    }
    ok &= !r.feed.head_taken();
    r.game.menu_open = true;
    r.feed.OnMenu(core::MenuStick::Other);
    r.Step();
    ok &= r.Neutral();
    if (!ok) std::fprintf(stderr, "both sticks held did not keep Start down without first person\n");
    return ok;
}
}  // namespace

int main() {
    bool ok = StillLeased();
    ok &= HoldBothSticks();
    for (int why = 0; why < 4; ++why) ok &= LostBinding(why);
    for (int edge = 0; edge < 4; ++edge) ok &= LeavePan(edge);
    ok &= StartWhilePanning(false);
    ok &= StartWhilePanning(true);
    ok &= NoFire();
    ListExit();
    MainMenu();
    KeepAnalog();
    return ok ? 0 : 1;
}
