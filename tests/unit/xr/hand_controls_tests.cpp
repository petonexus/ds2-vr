// Real pad packets through the inventory, panel and menu transitions.
#include "body_fixture.h"

namespace {

void Balance() {
    Game game;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame hands;
    hands.focused = hands.input.left.active = true;
    hands.pose.left.grip = {true, true, {{}, {-.1f, 1.4f, -.4f}}};
    std::string why;
    Check(feed.Begin(100, 60000, why), "begin for the wrist");
    const auto step = [&](unsigned tick, bool expected) {
        feed.Send(Frame(tick), hands);
        Check(feed.unstable() == expected, "balance warning at " + std::to_string(tick));
        Check(!Buttons(game), "a warning never squeezes a strap or drops the cargo");
    };
    step(100, false);
    game.unstable = true;
    step(110, true);
    game.silent = true;
    step(110, true);  // duplicate of an accepted tick
    step(120, false);
    game.silent = false;
    step(130, true);
    feed.Hold(true);
    step(140, false);
    feed.Hold(false);
    game.vehicle = true;
    step(150, false);
    game.vehicle.reset();
    step(160, false);
    game.vehicle = false;
    step(170, true);
    game.unstable = false;
    step(180, false);
    hands.focused = false;
    game.unstable = true;
    step(190, false);
    hands.focused = true;
    step(200, true);
    feed.End();
    Check(!feed.unstable(), "a closed session keeps no warning");
}

void Draw(bool pressed) {
    Game game;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame hands;
    hands.focused = hands.input.right.active = true;
    hands.pose.right.grip = {true, true, {{}, {.1f, 1.4f, -.4f}}};
    std::string why;
    Check(feed.Begin(100, 60000, why), "draw from empty hands");
    const auto step = [&](int tick, float trigger, std::string_view expected) {
        hands.input.right.trigger = trigger;
        game.requests.clear();
        feed.Send(Frame(tick), hands);
        const auto sent = Sent(game, "pad xr");
        Check(sent == "pad xr sample 5 " + std::to_string(tick) + " 0 0 0 0" + std::string(expected),
              "draw or swap with the trigger down: " + sent);
    };
    step(100, pressed ? .8f : 0, pressed ? " 0 0 204" : "");
    game.armed = true;
    game.firearm = R"(, "firearm": 37, "sight": false)";
    step(110, pressed ? .8f : 0, "");  // the first actual firearm report owns this very sample
    step(120, .8f, pressed ? "" : " 0 255 0");  // a real opening at draw is enough for a fresh pull
    game.firearm = R"(, "firearm": 43, "sight": true)";
    step(130, .8f, "");  // no pending shot is transferred to the new gun
    step(140, 0, "");
    step(150, .8f, " 0 255 204");
    game.firearm = R"(, "firearm": 37, "sight": true)";
    step(160, .8f, "");  // even after a shot, changing guns needs a release
    step(170, 0, "");
    step(180, .8f, " 0 255 204");
    game.firearm = R"(, "firearm": 37, "sight": true, "gun_changed": true)";
    step(190, .8f, "");  // a second gun of the same model does not inherit the held trigger
    game.firearm = R"(, "firearm": 37, "sight": true)";
    step(200, .8f, "");
    step(210, 0, "");
    step(220, .8f, " 0 255 204");
}

void PlacementTriggers() {
    Game game;
    game.first_person = true;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame hands;
    hands.focused = hands.input.left.active = hands.input.right.active = true;
    hands.pose.left.grip = {true, true, {{}, {-.15f, 1.4f, -.3f}}};
    hands.pose.right.grip = {true, true, {{}, {.15f, 1.4f, -.3f}}};
    hands.pose.right.aim = hands.pose.right.grip;
    std::string why;
    Check(feed.Begin(1000, 60000, why), "begin with a construction tool");
    const auto step = [&](int tick, float left, float right, std::string_view expected) {
        hands.input.left.trigger = left;
        hands.input.right.trigger = right;
        game.requests.clear();
        feed.Send(Frame(tick), hands);
        const auto sent = Sent(game, "pad xr");
        const auto wanted = "pad xr sample 5 " + std::to_string(tick) + " 0 0 0 0" + std::string(expected);
        if (sent != wanted)
            for (const auto& request : game.requests) std::fprintf(stderr, "%s\n", request.c_str());
        Check(sent == wanted, "the equipped builder takes fresh physical trigger input: " + sent);
    };
    step(1000, 0, 0, "");
    game.armed = true;
    game.firearm = R"(, "builder": 107, "builder_ready": true)";
    step(1010, 1, 1, "");
    step(1020, 0, 0, "");
    step(1030, 1, 1, " 0 255 0");
    step(1040, 1, 0, " 0 255 0");
    step(1050, 1, 1, " 0 255 0");  // a native preview that has not used the hand cannot confirm
    game.firearm = R"(, "builder": 107, "builder_ready": true, "builder_hand": true)";
    step(1052, 1, 1, " 0 255 0");  // gaining a preview while RT is down cannot confirm
    step(1054, 1, 0, " 0 255 0");
    step(1056, 1, 1, " 0 255 255");
    step(1060, 0, 1, "");
    step(1070, 1, 1, " 0 255 0");
    hands.pose.right.aim.tracked = false;
    step(1080, 1, 0, "");
    hands.pose.right.aim.tracked = true;
    step(1090, 1, 1, "");
    step(1100, 0, 0, "");
    step(1110, 1, 0, " 0 255 0");
    game.firearm = R"(, "builder": 107, "builder_ready": true, "builder_changed": true)";
    step(1120, 1, 1, "");

    game.firearm = R"(, "builder": 105, "builder_ready": true, "builder_hand": true, "builder_angle": 351)";
    step(1130, 0, 0, "");
    step(1140, 1, 0, " 0 255 0");
    step(1150, 1, 0, " 0 255 0");
    hands.input.right.stick_y = .85f;
    step(1170, 1, 0, " 16384 255 0");
    hands.input.right.stick_y = 0;
    step(1200, 1, 1, " 0 255 0");
    step(1370, 1, 1, " 0 255 0");
    step(1400, 1, 0, " 0 255 0");
    step(1420, 1, 1, " 0 255 255");

    hands.input.right.stick_y = -.9f;
    step(1440, 1, 0, " 0 255 0");
    step(1450, 0, 0, "");  // releasing the preview while down must not crouch
    hands.input.right.stick_y = 0;
    step(1460, 0, 0, "");
    hands.input.right.stick_y = -.9f;
    step(1470, 0, 0, " 512 0 0");  // a fresh push at rest still crouches with the tool equipped

    hands.input.right.stick_y = 0;
    game.firearm = R"(, "builder": 107, "builder_ready": true)";
    step(1490, 0, 0, "");
    hands.input.left.primary = true;
    step(1500, 0, 0, " 16384 0 0");  // the prompt's native X is available with a ladder equipped
    hands.input.left.primary = false;
    step(1510, 0, 0, "");
    step(1520, 1, 0, " 0 255 0");
    hands.input.left.primary = true;
    step(1530, 1, 0, " 16384 255 0");  // the same X reaches the ladder preview for native length selection
}

void PccProjectPress() {
    const auto pcc = core::BuildEquipment{105, true, false, true};
    xr::PlacementTriggers placement;
    core::PadKeys physical{}, pad{};
    const auto step = [&](std::uint64_t now, bool repeated = false) {
        pad = physical;
        placement.Apply(pad, physical, pcc, true, true, true, repeated);
        return placement.PccCycle(pad, physical, now, true, repeated);
    };
    Check(!step(100) && !step(110), "equip a PCC with the triggers released");
    physical.left_trigger = 255;
    Check(!step(120) && pad.left_trigger == 255, "LT prepares without choosing a project");
    physical.buttons = core::kPadX;
    Check(!step(125, true) && !(pad.buttons & core::kPadX), "a repeated sample keeps X off the gamepad");
    Check(step(130) && !(pad.buttons & core::kPadX), "one fresh X requests the PCC project without a world action");
    physical.right_trigger = 255;
    Check(!step(140) && !pad.right_trigger && !(pad.buttons & core::kPadX), "held X cannot repeat and RT cannot confirm");
    physical.buttons = 0;
    Check(!step(190) && !pad.right_trigger, "release X while the project changes");
    Check(!step(450) && !pad.right_trigger, "held RT cannot shoot after the project request");
    physical.right_trigger = 0;
    Check(!step(470), "release RT");
    physical.right_trigger = 255;
    Check(!step(490) && pad.right_trigger == 255, "a fresh RT resumes after the change");
}

void PccTilt() {
    auto tool = core::BuildTool(R"({"ok": true, "vehicle": false, "weapon": true, "builder": 105, )"
                                R"("builder_ready": true, "builder_hand": true, "builder_angle": 351})");
    Check(tool && tool->angle_project == 351, "the reply names the current adjustable project");
    xr::PlacementTriggers placement;
    core::PadKeys physical{}, pad{};
    const auto step = [&](std::uint64_t now, int y, bool tracked = true, bool duplicate = false, int x = 0) {
        pad = physical;
        placement.Apply(pad, physical, tool, true, tracked, tracked, duplicate);
        const core::PadStick stick{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
        Check(!placement.PccCycle(pad, physical, now, tracked, duplicate, stick), "a tilt never cycles the project");
        return (pad.buttons & core::kPadX) != 0;
    };
    step(100, 0);
    physical.left_trigger = 255;
    Check(!step(120, 27000), "a tilt held on entry cannot change a ramp");
    Check(!step(140, 0) && !step(150, 22000, true, false, 19000), "a diagonal turn does not adjust");
    Check(!step(170, 0) && !step(180, -27000), "down remains available for crouch");
    Check(!step(190, 0) && !step(190, 27000, true, true), "a duplicate does not start the command");
    Check(step(210, 27000) && step(240, 27000), "one up movement holds native X for several polls");
    Check(!step(410, 27000) && !step(450, 27000), "holding the stick cannot repeat");
    physical.right_trigger = 255;
    Check(!step(470, 27000) && !pad.right_trigger, "the change cannot confirm a placement");
    Check(!step(490, 0) && !pad.right_trigger, "recentering with RT held does not confirm");
    physical.right_trigger = 0;
    step(520, 0);
    Check(step(550, 27000), "a new stroke can adjust again");
    Check(!step(570, 27000, false) && !step(590, 27000), "tracking loss cancels the stroke");
    physical.left_trigger = 0;
    step(600, 0);
    physical.left_trigger = 255;
    Check(!step(620, 0) && pad.left_trigger == 255, "a fresh LT restores the preview after tracking loss");
    tool->angle_project = 350;
    Check(!step(640, 27000), "a different preview cannot take the pending motion");
    step(670, 0);
    tool->angle_project = 0;
    Check(!step(690, 27000), "a PCC without a visible angle cannot emit a native press");
    tool->angle_project = 351;
    step(720, 0);
    physical.right_trigger = 255;
    Check(!step(750, 27000) && !pad.right_trigger, "a simultaneous tilt and RT is never a placement");
    physical.right_trigger = 0;
    step(770, 0);
    Check(step(800, 28000), "one fresh stroke before an early release");
    step(820, 0);
    physical.right_trigger = 255;
    Check(!step(840, 0) && !pad.right_trigger, "an RT during the native pulse cancels it without placing");
    Check(!step(1000, 0) && !pad.right_trigger, "the attempted RT stays cancelled after the pulse");
}

void GrenadeTriggerHandoff() {
    Game game;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame hands;
    hands.focused = hands.input.right.active = true;
    hands.pose.right.grip = {true, true, {{}, {.1f, 1.4f, -.4f}}};
    std::string why;
    Check(feed.Begin(100, 60000, why), "begin grenade handoff");
    const auto step = [&](int tick, float trigger, std::string_view expected) {
        hands.input.right.trigger = trigger;
        game.requests.clear();
        feed.Send(Frame(tick), hands);
        const auto sent = Sent(game, "pad xr");
        Check(sent == "pad xr sample 5 " + std::to_string(tick) + " 0 0 0 0" + std::string(expected),
              "grenade trigger at " + std::to_string(tick) + ": " + sent);
    };
    step(100, 0, "");
    game.armed = true;
    game.firearm = R"(, "grenade": 37)";
    step(110, .8f, "");
    step(120, .8f, "");
    step(130, 0, "");
    step(140, .8f, " 0 0 204");  // a fresh physical trigger goes to the base game
    game.firearm = R"(, "grenade": 37, "grenade_changed": true)";
    step(150, .8f, "");
    game.firearm = R"(, "grenade": 37)";
    step(160, .8f, "");
    hands.pose.right.grip.tracked = false;
    step(170, 0, "");
    hands.pose.right.grip.tracked = true;
    step(180, .8f, "");
    step(190, 0, "");
    step(200, .8f, " 0 0 204");
    hands.input.right.lost_pressure = .8f;
    hands.input.right.squeeze_inactive = true;
    step(210, .8f, "");  // the hand packet is paused even while the index trigger still reads active
    hands.input.right.lost_pressure = 0;
    hands.input.right.squeeze_inactive = false;
    step(220, .8f, "");
    step(230, 0, "");
    step(240, .8f, " 0 0 204");
}

// Default grenades: the right grip shows the game's arc, the right trigger throws, and the left hand takes no part.
void GrenadeArc() {
    Game game;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame hands;
    hands.focused = hands.input.right.active = true;
    hands.pose.right.grip = {true, true, {{}, {.1f, 1.4f, -.4f}}};
    std::string why;
    Check(feed.Begin(100, 60000, why), "begin grenade arc");
    const auto step = [&](int tick, float squeeze, float trigger, std::string_view expected) {
        hands.input.right.squeeze = squeeze;
        hands.input.right.trigger = trigger;
        game.requests.clear();
        feed.Send(Frame(tick), hands);
        const auto sent = Sent(game, "pad xr");
        Check(sent == "pad xr sample 5 " + std::to_string(tick) + " 0 0 0 0" + std::string(expected),
              "grenade arc at " + std::to_string(tick) + ": " + sent);
    };
    game.armed = true;
    game.firearm = R"(, "grenade": 37, "grenade_aimed": true)";
    hands.input.right.squeeze = .9f;
    feed.Send(Frame(100), hands);  // the grip is already held when the game first reports the grenade
    step(105, .9f, 0, "");  // so it is not an aim
    step(110, 0, 0, "");
    step(120, .9f, 0, " 0 255 0");  // the right grip alone shows the arc
    step(130, .5f, 0, " 0 255 0");  // a hand that loosens a little keeps the arc
    step(140, .9f, .8f, " 0 255 255");  // and the right trigger throws it
    game.firearm = R"(, "grenade": 37, "grenade_aimed": false, "grenade_throwing": true)";
    step(150, .2f, 0, " 0 255 0");  // the game has it now, and needs the aim until the grenade is out
    game.firearm = R"(, "grenade": 37, "grenade_aimed": true, "grenade_throwing": false)";
    step(251, .2f, 0, "");
    step(260, .9f, 0, " 0 255 0");
    hands.pose.right.grip.tracked = false;
    step(270, .9f, 0, " 0 255 0");  // out of sight for a moment, with the grip still pressed
    hands.pose.right.grip.tracked = true;
    step(280, .9f, 0, " 0 255 0");
    step(290, 0, 0, "");
    feed.SetImmersiveGrenades(true);
    step(300, .9f, 0, "");  // the immersive mode does not show the arc
}

void GrenadeSwingRelease() {
    Game game;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame hands;
    hands.focused = hands.input.right.active = true;
    hands.pose.right.grip = {true, true, {{}, {.1f, 1.4f, -.4f}}};
    game.armed = true;
    game.firearm = R"(, "grenade": 37, "grenade_swing": false, "grenade_aimed": true)";  // as it answers until it has a swing
    feed.SetImmersiveGrenades(true);
    std::string why;
    Check(feed.Begin(100, 60000, why), "begin immersive grenade");
    const auto step = [&](int tick, float z, float squeeze, float trigger = 0) {
        hands.pose.right.grip.pose.position.z = z;
        hands.input.right.squeeze = squeeze;
        hands.input.right.trigger = trigger;
        game.requests.clear();
        feed.Send(Frame(tick), hands);
        return Sent(game, "pad xr");
    };
    step(100, -.30f, 0);
    step(110, -.30f, 0);
    Check(step(120, -.30f, 0, .8f) == "pad xr sample 5 120 0 0 0 0", "the manual trigger cannot throw in immersive mode");
    step(130, -.30f, 0);
    for (int tick = 140; tick < 460; tick += 20)
        Check(step(tick, -.30f, .9f) == "pad xr sample 5 " + std::to_string(tick) + " 0 0 0 0 0 255 0", "the closed grip aims");
    step(460, -.30f, .9f);
    step(480, -.35f, .9f);
    step(500, -.40f, .9f);
    const auto release = step(520, -.45f, 0);
    const auto pose = Sent(game, "arms");
    Check(release == "pad xr sample 5 520 0 0 0 0 0 255 255" && pose.find(" swing lost 520") != std::string::npos,
          "opening near the end of a continuous swing sends the measured throw and presses fire: " + release + " / " + pose);
    const auto regrip = step(540, -.47f, .9f);
    Check(regrip == "pad xr sample 5 540 0 0 0 0 0 255 255" &&
          Sent(game, "arms").find(" swing lost 520") != std::string::npos,
          "closing the hand early keeps the released swing and its continuous native press: " + regrip);
    game.firearm = R"(, "grenade": 37, "grenade_swing": true, "grenade_aimed": false, "grenade_throwing": true)";
    Check(step(550, -.47f, 0) == "pad xr sample 5 550 0 0 0 0 0 255 0", "the game has the throw, so fire comes up and the aim stays");
    game.firearm = R"(, "grenade": 37, "grenade_swing": true, "grenade_aimed": true)";
    Check(step(560, -.47f, 0) == "pad xr sample 5 560 0 0 0 0 0 255 0", "one reply that misses the throw does not end the aim");
    step(620, -.47f, 0);
    Check(step(651, -.47f, 0) == "pad xr sample 5 651 0 0 0 0", "the throw ends, and an open hand cannot repeat it");
    step(660, -.30f, .9f);
    step(670, -.35f, .9f);
    hands.pose.right.grip.tracked = false;
    step(690, -.40f, .9f);
    hands.pose.right.grip.tracked = true;
    Check(step(710, -.45f, 0) == "pad xr sample 5 710 0 0 0 0", "tracking loss cancels an unfinished swing");

    step(1040, -.30f, 0);
    for (int tick = 1050; tick < 1390; tick += 20) step(tick, -.30f, .9f);
    step(1390, -.35f, .9f);
    step(1410, -.40f, .9f);
    game.firearm = R"(, "grenade": 37, "grenade_swing": false)";
    Check(step(1430, -.45f, 0) == "pad xr sample 5 1430 0 0 0 0 0 255 0", "the aim waits for the game to accept a new swing");
    step(1460, -.46f, .9f);
    step(1500, -.46f, .9f);
    game.firearm = R"(, "grenade": 37, "grenade_swing": true, "grenade_aimed": true)";
    Check(step(1530, -.46f, .9f) == "pad xr sample 5 1530 0 0 0 0 0 255 255" &&
          Sent(game, "arms").find(" swing lost 1430") != std::string::npos,
          "the new gesture has a full press once the game accepts its still-fresh release");
    Check(step(1580, -.46f, .9f) == "pad xr sample 5 1580 0 0 0 0 0 255 255", "the delayed press is continuous");
    game.firearm = R"(, "grenade": 37, "grenade_swing": true, "grenade_throwing": true)";
    Check(step(1620, -.46f, .9f) == "pad xr sample 5 1620 0 0 0 0 0 255 0", "the delayed press ends as the game takes it");
    Check(Sent(game, "arms").find(" swing lost 1430") != std::string::npos, "the game's pending throw still has velocity after the press");
    Check(step(1710, -.46f, .9f) == "pad xr sample 5 1710 0 0 0 0 0 255 0", "a gap in the poses does not take back the aim");
    Check(step(1861, -.46f, .9f) == "pad xr sample 5 1861 0 0 0 0", "a gap the game's own pad does not outlast does");
}

void NativeThrowableTriggers() {
    Game game;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame hands;
    hands.focused = hands.input.left.active = hands.input.right.active = true;
    hands.pose.right.grip = {true, true, {{}, {.1f, 1.4f, -.4f}}};
    game.armed = true;
    game.firearm = R"(, "grenade": 79, "grenade_swing": false)";
    feed.SetImmersiveGrenades(true);
    std::string why;
    Check(feed.Begin(100, 60000, why), "begin with an immersive grenade selected");
    feed.Send(Frame(100), hands);
    hands.input.right.trigger = .8f;
    game.firearm.clear();  // armed, without a firearm, grenade or construction classification
    feed.Send(Frame(110), hands);
    Check(Sent(game, "pad xr") == "pad xr sample 5 110 0 0 0 0", "a held grenade trigger cannot cross into a native throwable");
    hands.input.left.trigger = .8f;
    hands.input.right.trigger = 0;
    feed.Send(Frame(120), hands);
    Check(Sent(game, "pad xr") == "pad xr sample 5 120 0 0 0 0 0 204 0", "the native throwable can use ordinary aim");
    hands.input.right.trigger = .8f;
    feed.Send(Frame(130), hands);
    Check(Sent(game, "pad xr") == "pad xr sample 5 130 0 0 0 0 0 204 204", "a fresh native trigger works in immersive grenade mode");
}

void MenuTrigger() {
    Game game;
    game.menu_open = true;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame hands;
    hands.focused = hands.input.right.active = true;
    hands.pose.right.grip = {true, true, {{}, {.1f, 1.4f, -.4f}}};
    hands.input.right.trigger = .8f;
    std::string why;
    Check(feed.Begin(100, 60000, why, true) && !feed.Send(Frame(100), hands), "begin in the menu");
    Check(Sent(game, "pad xr") == "pad xr sample 5 100 0 0 0 0 0 0 204", "the native menu still gets its own trigger");
    game.menu_open = false;
    feed.Return(200);
    Check(!feed.Send(Frame(200), hands), "wait for first person");
    game.armed = true;
    game.firearm = R"(, "firearm": 37, "sight": true)";
    Check(feed.Send(Frame(500), hands), "acquire the head and hands together");
    Check(Sent(game, "pad xr") == "pad xr sample 5 500 0 0 0 0", "a held menu trigger must not fire on the first frame back");
    hands.input.right.trigger = 0;
    feed.Send(Frame(510), hands);
    hands.input.right.trigger = .8f;
    feed.Send(Frame(520), hands);
    Check(Sent(game, "pad xr").ends_with(" 0 255 204"), "a fresh pull works after the menu");
    // The camera can leave and return between two controller frames.
    feed.Return(570);
    feed.Send(Frame(580), hands);
    Check(Sent(game, "pad xr") == "pad xr sample 5 580 0 0 0 0", "a return between samples also needs a release");
}


void OpeningTheForeEndKeepsTheAcceptedPull() {
    for (int interruption = 0; interruption < 5; ++interruption) {
        Game game;
        game.armed = true;
        game.aimed = true;
        game.firearm = R"(, "firearm": 158, "sight": true)";
        xr::BodyFeed feed(game.Ask());
        xr::ControllerFrame hands;
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        hands.pose.left.grip = {true, true, {{}, {.02f, 1.31f, -.45f}}};
        hands.pose.right.grip = {true, true, {{}, {.02f, 1.31f, -.15f}}};
        hands.input.left.squeeze = 1;
        std::string why;
        Check(feed.Begin(100, 60000, why) && feed.Send(Frame(100), hands), "the long gun already has support");
        feed.Send(Frame(110), hands);
        hands.input.right.trigger = .8f;
        game.reject_pad = interruption == 4;
        feed.Send(Frame(125), hands);
        Check(Sent(game, "pad xr").ends_with(" 0 255 204"), "the supported trigger was sent to the native pad");
        game.reject_pad = false;
        game.aimed = false;
        hands.input.left.squeeze = 0;
        if (interruption == 1) hands.input.left.squeeze_inactive = true;
        if (interruption == 2) hands.pose.left.grip.tracked = false;
        if (interruption == 3) game.firearm = R"(, "firearm": 158, "sight": true, "gun_changed": true)";
        feed.Send(Frame(141), hands);
        const auto sent = Sent(game, "pad xr");
        if (interruption == 0) {
            Check(sent.ends_with(" 0 255 204"), "opening the tracked fore-end cannot drop LT under its existing RT");
            hands.input.right.trigger = 0;
            feed.Send(Frame(172), hands);
            Check(Sent(game, "pad xr") == "pad xr sample 5 172 0 0 0 0", "let go of both requests when RT opens");
        } else if (interruption == 3) {
            Check(sent == "pad xr sample 5 141 0 0 0 0", "an exchanged same-model firearm cannot inherit this trigger");
        } else {
            Check(sent.ends_with(" 0 0 204"), "a lost binding, lost pose or rejected trigger cannot claim a voluntary support release");
        }
        feed.End();
    }
}


void HeldFireDoesNotRestartAfterNativeReload() {
    Game game;
    game.armed = true;
    const std::string ready = R"(, "firearm": 158, "sight": true)";
    game.firearm = ready;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame hands;
    hands.focused = hands.input.left.active = hands.input.right.active = true;
    hands.pose.left.grip = {true, true, {{}, {.02f, 1.31f, -.45f}}};
    hands.pose.right.grip = {true, true, {{}, {.02f, 1.31f, -.15f}}};
    hands.input.left.trigger = 1;
    std::string why;
    Check(feed.Begin(100, 60000, why), "begin with a finite long gun");
    const auto frame = [&](std::uint64_t tick, int right, bool reload_button, std::string_view message) {
        game.requests.clear();
        hands.input.right.secondary = reload_button;
        Check(feed.Send(Frame(tick), hands), "take the current tracked control sample");
        const auto pad = Sent(game, "pad xr");
        const int buttons = reload_button ? core::kPadB : 0;
        const auto tail = " " + std::to_string(buttons) + " 255 " + std::to_string(right);
        Check(pad.ends_with(tail) && Buttons(game) == buttons, std::string(message) + ": " + pad);
    };
    frame(100, 0, false, "an open trigger arms the control");
    hands.input.right.trigger = .8f;
    for (const auto tick : {116u, 132u, 149u, 166u})
        frame(tick, 204, false, "normal automatic shots keep the accepted physical pressure");
    game.firearm = R"(, "firearm_unready": 158, "reloading": true)";
    for (std::uint64_t tick = 183; tick < 3100; tick += 17)
        frame(tick, 0, false, "native state 8 holds RT without requesting another reload");
    game.firearm = ready;
    frame(3110, 0, false, "the continuous hold cannot shoot the full new magazine");
    frame(3130, 0, true, "a deliberate B still goes to the game while the old pull is blocked");
    hands.input.right.trigger_inactive = true;
    hands.input.right.trigger = 0;
    frame(3150, 0, false, "zero from an unavailable binding does not arm RT");
    hands.input.right.trigger_inactive = false;
    hands.input.right.trigger = .8f;
    frame(3170, 0, false, "the original press cannot resume on restored tracking");
    hands.input.right.trigger = 0;
    frame(3190, 0, false, "a genuine open trigger clears the block");
    hands.input.right.trigger = .8f;
    frame(3210, 204, false, "a new pressure starts the next magazine");
}

void Firearm() {
    Game game;
    const auto ready = R"(, "firearm": 37, "sight": false)";
    const auto aimed = R"(, "firearm": 37, "sight": true)";
    game.armed = true;
    game.firearm = ready;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame hands;
    hands.focused = hands.input.right.active = true;
    hands.pose.right.grip = {true, true, {{}, {.1f, 1.4f, -.4f}}};
    std::string why;
    Check(feed.Begin(100, 60000, why) && feed.Send(Frame(100), hands), "a firearm in the right hand");
    const auto sample = [&](int time, float squeeze, float trigger, std::string_view keys) {
        hands.input.right.squeeze = squeeze;
        hands.input.right.trigger = trigger;
        game.requests.clear();
        feed.Send(Frame(time), hands);
        const auto sent = Sent(game, "pad xr");
        Check(sent == "pad xr sample 5 " + std::to_string(time) + " 0 0 0 0" + std::string(keys), "firearm controls: " + sent);
    };
    sample(110, 0, 0, "");
    sample(120, 1, 0, " 0 255 0");  // fresh right grip aims, never fires
    Check(!feed.sight(), "a squeeze alone is not a sight");
    Check(xr::GunButtons(hands) == (4096 | 256 | 8), "a physical grip is distinct from the aim request");
    auto inactive = hands;
    inactive.input.right.squeeze_inactive = true;
    Check(xr::GunButtons(inactive) == (4096 | 256), "an unbound squeeze is not a physical grip");
    inactive.focused = false;
    Check(!xr::GunButtons(inactive), "a focus loss clears the input log");
    Check(feed.gun_requests() == (2048 | 32), "a right grip asks for aim with no fire request");
    game.firearm = aimed;
    sample(130, 1, .8f, " 0 255 204");
    Check(feed.sight(), "a tracked, aimed firearm has a sight");
    sample(132, 0, .8f, " 0 255 204");  // releasing a support cannot drop a sustained aimed pull
    sample(134, 1, .8f, " 0 255 204");
    sample(136, 0, .8f, " 0 255 204");
    sample(140, 0, 0, "");
    game.firearm = ready;
    sample(142, 1, .8f, " 0 255 204");
    sample(144, 0, .8f, " 0 0 204");  // no confirmed sight to preserve
    sample(146, 0, 0, "");
    sample(150, 0, 1, " 0 255 0");  // with no other hand, bring up aim first
    sample(160, 0, 0, "");
    game.firearm = aimed;
    sample(200, 0, 0, "");  // a released trigger never fires later
    game.firearm = ready;
    sample(220, 0, .8f, " 0 255 0");
    game.firearm = aimed;
    sample(250, 0, .8f, " 0 255 0");  // the game has just entered aim
    Check(feed.current_grip(), "the accepted right hand may identify a submitted point");
    game.silent = game.reject_pad = true;
    sample(250, 0, .8f, "");  // a second XR pose in the same game tick cannot send a new trigger edge
    Check(feed.sight(), "the fresh sight of the same game tick survives a duplicate arm sample");
    Check(!feed.current_grip(), "a duplicate pose did not drive this tick's physical gun");
    Check(feed.gun_requests() == (2048 | 16 | 32), "a rejected duplicate keeps the accepted aim, no false release");
    game.silent = game.reject_pad = false;
    sample(320, 0, .8f, " 0 255 0");
    Check(feed.gun_requests() == (2048 | 16 | 32), "a waiting trigger has not reached the pad");
    sample(380, 0, .8f, " 0 255 204");
    Check(feed.gun_requests() == (2048 | 16 | 32 | 64), "the trigger reaches the pad after the aiming delay");
    game.reject_pad = true;
    sample(388, 0, .8f, " 0 255 204");
    Check(feed.gun_requests() == (2048 | 16), "a refused packet at a new tick is not an accepted shot request");
    game.reject_pad = false;
    game.firearm = ready;
    sample(390, 0, .8f, " 0 255 204");  // do not create another trigger edge
    sample(400, 0, 0, "");
    sample(410, 1, 0, " 0 255 0");
    game.firearm = R"(, "firearm": 43, "sight": false)";
    sample(420, 1, 0, "");  // a grip held through a change of weapon does not aim
    sample(430, 0, 0, "");
    game.firearm = aimed;
    sample(440, 0, 0, "");
    feed.Hold(true);
    Check(!feed.sight(), "the panel takes the sight immediately");
    sample(450, 1, 0, "");
    feed.Hold(false);
    sample(460, 1, 0, "");
    sample(470, 0, 0, "");
    hands.pose.right.grip.tracked = false;
    sample(480, 1, 0, "");
    Check(!feed.sight(), "lost tracking clears the sight");
    hands.pose.right.grip.tracked = true;
    sample(490, 1, 0, "");
    sample(500, 0, 0, "");
    game.silent = true;
    sample(510, 1, 0, "");
    Check(!feed.sight(), "a stale sample does not own the sight");
    game.silent = false;
    game.vehicle = true;
    sample(520, 0, .8f, " 0 0 204");  // the right pedal is independent
    Check(!feed.sight(), "the wheel has no firearm controls");
    game.vehicle = false;
    game.firearm.clear();
    sample(530, 0, 0, "");
    sample(540, 1, 0, "");  // the cord is not a firearm
    game.firearm = ready;
    sample(550, 1, 1, "");  // neither control held on draw presses anything
    sample(560, 0, 0, "");
    sample(570, 0, 1, " 0 255 0");
    hands.focused = false;
    sample(580, 0, 1, "");
    hands.focused = true;
    sample(590, 0, 1, "");
    hands.input.right.trigger_inactive = true;
    sample(600, 0, 0, "");  // a disappearing binding cannot rearm the trigger
    hands.input.right.trigger_inactive = false;
    sample(610, 0, 1, "");
    sample(620, 0, 0, "");
    sample(630, 0, 1, " 0 255 0");
    game.firearm = aimed;
    sample(640, 0, 1, " 0 255 0");
    sample(960, 0, 1, "");  // no delayed shot after a gap
    sample(970, 0, 0, "");
    hands.input.left.active = true;
    hands.input.left.trigger = .8f;
    sample(980, 0, .8f, " 0 204 204");  // ordinary aimed trigger pressure is unchanged
    hands.input.left.trigger = 0;
    game.firearm = ready;
    sample(990, 0, 0, "");
    sample(1000, 0, 1, " 0 255 0");
    game.silent = true;
    sample(1010, 0, 1, "");
    sample(1020, 0, 1, "");  // consecutive stale samples cannot turn the pending pull into an attack
    game.silent = false;
    sample(1030, 0, 1, "");
    sample(1040, 0, 0, "");
    sample(1050, 0, 1, " 0 255 0");
    hands.pose.right.grip.tracked = false;
    game.firearm.clear();  // the game still sees the weapon but has no tracked arm
    sample(1060, 0, 1, "");
    sample(1070, 0, 1, "");
    hands.pose.right.grip.tracked = true;
    game.firearm = aimed;
    sample(1080, 0, 1, "");  // an interrupted pull needs an actual release
    sample(1090, 0, 0, "");
    sample(1100, 0, 1, " 0 255 255");  // keep an already raised sight up for a fresh single-hand pull
    sample(1110, 0, 0, "");
    game.firearm = ready;
    sample(1120, 0, 1, " 0 255 0");
    for (int t = 1220; t < 1720; t += 100) sample(t, 0, 1, " 0 255 0");
    sample(1720, 0, 1, "");  // the game never confirmed aim
    game.vehicle = true;
    sample(1730, 0, 1, " 0 0 255");
    game.vehicle = false;
    sample(1740, 0, 0, "");
    sample(1750, 0, 1, " 0 255 0");
    feed.Hold(true);
    hands.input.left.trigger = .8f;
    sample(1760, 0, 1, "");  // panel may keep fingers curled for cargo, never for the firearm pad
    game.silent = true;
    sample(1770, 0, 1, "");
    game.silent = false;
    hands.input.left.trigger = 0;
    feed.Hold(false);
    sample(1780, 0, 1, "");  // closing with a frozen pull is not a new shot
    sample(1790, 0, 0, "");
    game.firearm = aimed;
    sample(1800, 0, .8f, " 0 255 204");
    hands.pose.right.grip.tracked = false;
    sample(1810, 0, .8f, "");  // interrupted assisted fire cannot fall back to camera aim
    hands.pose.right.grip.tracked = true;
    sample(1820, 0, .8f, "");
    sample(1830, 0, 0, "");
    sample(1840, 0, .8f, " 0 255 204");
    feed.End();
    Check(!feed.sight(), "no sight after returning the arm lease");
}

void ListInTheTerminal() {
    Game game;
    game.menu_open = true;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame controllers;
    controllers.focused = controllers.input.left.active = true;
    controllers.pose.left.grip = {true, true, {{}, {-0.2f, 1.2f, -0.5f}}};
    std::string why;
    Check(feed.Begin(100, 60000, why, true), "the terminal list accepts the pad");
    feed.OnMenu(core::MenuStick::List);
    feed.Send(Frame(100), controllers);
    controllers.input.left.stick_y = 1;
    feed.Send(Frame(110), controllers);
    Check(Sent(game, "pad xr") == "pad xr sample 5 110 0 0 0 0 1 0 0", "the list takes up from the hip: " + Sent(game, "pad xr"));
    feed.Hold(true);
    feed.Send(Frame(120), controllers);
    Check(!Buttons(game), "the settings panel owns the list stick");
    feed.Hold(false);
    feed.Send(Frame(130), controllers);
    Check(!Buttons(game), "a held stick cannot navigate as settings close");
    controllers.input.left.stick_y = 0;
    feed.Send(Frame(140), controllers);
    controllers.input.left.stick_y = -1;
    feed.Send(Frame(150), controllers);
    Check(Buttons(game) == core::kPadDown, "a fresh push can navigate again");
    feed.End();
}

void WheelInTheTerminal() {
    Game game;
    game.menu_open = true;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame controllers;
    controllers.focused = controllers.input.left.active = true;
    auto& grip = controllers.pose.left.grip;
    grip = {true, true, {{}, {-0.14f, 1.66f, 0.07f}}};
    std::string why;
    Check(feed.Begin(100, 60000, why, true), "the terminal accepts pad input without first person");
    feed.OnMenu(core::MenuStick::TerminalMap);
    feed.Send(Frame(100), controllers);
    controllers.input.left.stick_x = -1;
    feed.Send(Frame(110), controllers);
    Check(Buttons(game) == core::kPadLeft, "the left stick can request the wheel");
    controllers.input.left.stick_x = 0;
    grip = {true, true, {{}, {-0.2f, 1.2f, -0.5f}}};
    feed.Send(Frame(120), controllers);
    controllers.input.left.stick_y = 1;
    feed.Send(Frame(130), controllers);
    Check(Buttons(game) == core::kPadUp, "the hand at the hip controls the wheel: " + Sent(game, "pad xr"));
    controllers.input.left.stick_y = 0;
    feed.Hold(true);
    feed.Send(Frame(140), controllers);
    feed.Hold(false);
    controllers.input.left.stick_y = 1;
    feed.Send(Frame(150), controllers);
    Check(Sent(game, "pad xr").ends_with(" 0 32767 0 0"), "opening the panel gives back the map stick");
    feed.End();
}

}  // namespace

int main() {
    Balance();
    PlacementTriggers();
    PccProjectPress();
    PccTilt();
    GrenadeTriggerHandoff();
    GrenadeArc();
    GrenadeSwingRelease();
    NativeThrowableTriggers();
    Draw(true);
    Draw(false);
    MenuTrigger();
    Firearm();
    OpeningTheForeEndKeepsTheAcceptedPull();
    HeldFireDoesNotRestartAfterNativeReload();
    ListInTheTerminal();
    WheelInTheTerminal();
}
