#include "body_fixture.h"

namespace {

void OneFrame() {
    Game game;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame controllers;
    controllers.focused = true;
    controllers.pose.left.grip = {true, true, {{}, {-0.25f, 1.2f, -0.5f}}};
    Check(!feed.Send(Frame(90), controllers) && game.requests.empty(), "nothing is sent before the start");
    std::string why;
    Check(feed.Begin(100, 60000, why) && why.empty() && game.requests == std::vector<std::string>{"pad xr begin 5000", "viewpoint status"},
          "the controls come first, as menus need them");
    game.requests.clear();
    Check(feed.Send(Frame(100), controllers), "the game takes the neutral head");
    Check(game.requests == std::vector<std::string>{"head begin 5000", "arms begin 5000", "pad xr sample 5 100 0 0 0 0",
                                                    "arms sample 7 100 0 0 -0.1 0 0 0 1 -0.25 -0.5 -0.5 0 0 0 1 0 0 0 lost", "head sample 6 100 10 0 0 0 1 0 0 0"},
          "eyes over the body and a grip 50 cm in front, with the original neck pose for the torso and one tick");
    feed.Send(Frame(102), controllers);  // the world, with nothing held yet
    game.requests.clear();
    controllers.input.right = {.active = true, .trigger = 1, .squeeze = 0.7f, .primary = true};
    controllers.input.left = {.active = true, .trigger = 0.5f, .squeeze = 0.2f, .stick_click = true, .secondary = true, .menu = true};
    feed.Send(Frame(105), controllers);
    const auto pad = Sent(game, "pad xr");
    const auto arms = Sent(game, "arms");
    Check(pad == "pad xr sample 5 105 0 0 0 0 " + std::to_string(0x8000 | 0x10) + " 128 255",
          "in the world right A is the game's Y, left Y waits to be a tap or a hold, the click of a resting stick waits for the "
          "other one, and Start and both triggers reach the gamepad: " + pad);
    Check(arms == "arms sample 7 105 0 0 -0.1 0 0 0 1 -0.25 -0.5 -0.5 0 0 0 1 0.5 0.2 1 lost pause 1",
          "menu pauses cargo but the trigger, grip and thumb still close the fingers: " + arms);
    game.requests.clear();
    controllers.focused = false;
    Check(!feed.Send(Frame(110, 0.5f), controllers) && game.requests[0] == "pad xr sample 5 110 0 0 0 0" &&
          game.requests[1] == "arms sample 7 110 neutral" && game.requests.back() == "head sample 6 110 11 neutral",
          "losing focus lets go of the keys, the head and the hands");
    game.requests.clear();
    feed.End();
    Check(game.requests == std::vector<std::string>{"arms end 7", "head end 6", "pad xr end 5"}, "the end returns every lease");
    feed.End();
    Check(!feed.Send(Frame(120), controllers) && game.requests.size() == 3, "nothing follows the end");
}

// The floor goes along only with a hand low enough to be moved: 1.2 m up, as in the first frame, the sample is what it always was.
void AHandNearTheFloor() {
    Game game;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame controllers;
    controllers.focused = true;
    controllers.pose.left.grip = {true, true, {{}, {-.25f, 1.2f, -.5f}}};
    controllers.pose.right.grip = {true, true, {{}, {.25f, .81f, -.5f}}};
    std::string why;
    Check(feed.Begin(100, 60000, why) && feed.Send(Frame(100), controllers), "the hands join");
    Check(Sent(game, "arms").find("floor") == std::string::npos, "above 80 cm no hand moves: " + Sent(game, "arms"));
    controllers.pose.right.grip.pose.position.y = .04f;
    feed.Send(Frame(105), controllers);
    const auto low = Sent(game, "arms");
    Check(low.find(" floor 1.7") != std::string::npos, "a hand at the floor says how far down it is: " + low);
}

void Straps() {
    Game game;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame controllers;
    controllers.focused = true;
    std::string why;
    Check(feed.Begin(100, 60000, why) && feed.Send(Frame(100), controllers), "the head joins");
    controllers.input.left = {.active = true, .squeeze = 1};
    controllers.input.right = {.active = true, .squeeze = 1};
    const auto pad = [&](std::uint64_t tick) {
        game.requests.clear();
        feed.Send(Frame(tick), controllers);
        return Sent(game, "pad xr");
    };
    const auto straps = pad(105);
    Check(straps.ends_with(" 255 255"), "both grips hold the straps: " + straps);
    game.nearby = "[true, false]";
    pad(110);
    const auto cargo = pad(115);
    Check(cargo == "pad xr sample 5 115 0 0 0 0", "a hand near a free piece takes it rather than a strap: " + cargo);
    game.silent = true;
    pad(115);
    game.silent = false;
    Check(pad(117) == "pad xr sample 5 117 0 0 0 0", "a duplicate tick cannot turn a cargo hold back into two straps");
    game.nearby = "[false, false]";
    pad(120);
    const auto again = pad(125);
    Check(again.ends_with(" 255 255"), "with no piece near, both grips hold the straps again: " + again);
    game.armed = true;
    pad(126);
    const auto away = pad(128);
    Check(away == "pad xr sample 5 128 0 0 0 0", "with a weapon out the grips fire nothing, and a left grip away from the gun does nothing: " + away);
    game.aimed = true;
    pad(130);
    const auto gun = pad(135);
    Check(gun == "pad xr sample 5 135 0 0 0 0 0 255 0", "a left hand on the gun brings up its aim: " + gun);
    game.silent = true;
    pad(140);
    const auto blank = pad(145);
    Check(blank == "pad xr sample 5 145 0 0 0 0 0 255 0", "a reply that says nothing keeps the gun's controls, so the grips do not fire: " + blank);
    game.nearby = "[true, false]";
    game.silent = false;
    pad(150);
    const auto beside = pad(155);
    Check(beside == "pad xr sample 5 155 0 0 0 0 0 255 0", "a piece near the left hand does not take the aim from it: " + beside);
    feed.Hold(true);
    Check(pad(160) == "pad xr sample 5 160 0 0 0 0", "the support hand cannot raise the weapon through the panel");
    feed.Hold(false);
    Check(pad(165).ends_with(" 255 0"), "the support hand aims again after the panel closes");
    controllers.focused = false;
    Check(pad(170) == "pad xr sample 5 170 0 0 0 0", "loss of focus cancels synthetic aim immediately");
}

void Menu() {
    Game game;
    game.first_person = true;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame controllers;
    controllers.focused = true;
    std::string why;
    Check(feed.Begin(1000, 5000, why) && feed.Send(Frame(1000), controllers), "start in first person");
    game.ended = game.refused = "head";
    Check(!feed.Send(Frame(1100, 0.1f), controllers), "a menu ends the head lease");
    game.ended.clear();
    game.requests.clear();
    Check(!feed.Send(Frame(1110, 0.1f), controllers) && game.requests.size() == 2, "wait before asking again, with the controls alive");
    game.requests.clear();
    Check(!feed.Send(Frame(1360, 0.1f), controllers) && game.requests[0].starts_with("pad xr sample"), "let the menu open first");
    game.requests.clear();
    game.refused.clear();
    game.menu_open = true;
    Check(!feed.Send(Frame(3100, 0.1f), controllers) && game.requests[0] == "viewpoint on" &&
          game.requests[1].starts_with("pad xr sample"), "an open menu keeps first person, the head and the hands");
    game.menu_open = false;
    game.requests.clear();
    for (std::uint64_t at = 3200; at < 3400; at += 50) feed.Send(Frame(at, 0.1f), controllers);
    Check(std::find(game.requests.begin(), game.requests.end(), "viewpoint on") != game.requests.end(),
          "ask for first person once the menu is gone");
    Check(feed.Send(Frame(3650, 0.1f), controllers) && game.requests.back().starts_with("head sample 6 3650 365 ") &&
          std::find(game.requests.begin(), game.requests.end(), "head begin 2350") != game.requests.end(),
          "then for the head, with the time that is left");
    game.ended = "head";
    feed.Send(Frame(3700, 0.1f), controllers);
    game.ended.clear();
    game.requests.clear();
    feed.Return(3750);
    feed.Send(Frame(3750, 0.1f), controllers);
    Check(game.requests.front() == "viewpoint on", "a menu that is known to be over is not waited for");
    Check(!feed.Send(Frame(6000), controllers), "the whole feed ends on time");
}

void ReturnBeforeExpiry() {
    for (int mode = 0; mode < 4; ++mode) {
        Game game;
        game.first_person = true;
        xr::BodyFeed feed(game.Ask());
        xr::ControllerFrame controls;
        controls.focused = true;
        std::string why;
        Check(feed.Begin(1000, 5000, why, true) && feed.Send(Frame(1000), controls), "start with a live head");
        feed.Return(1200);
        if (mode == 1) Check(feed.Send(Frame(1205), controls), "the old lease can also survive a return");
        if (mode == 2) controls.input.left.active = controls.input.left.menu = true;
        const std::uint64_t lost = mode == 3 ? 1450 : 1210;
        game.ended = "head";
        Check(!feed.Send(Frame(lost), controls) && !feed.head_taken(), "the old head expires after the return");
        game.ended.clear();
        game.requests.clear();
        controls.input.left.menu = false;
        Check(!feed.Send(Frame(lost + 10), controls), "a new camera always gets the full blend time");
        if (mode == 0) {
            Check(!game.requests.empty() && game.requests.front() == "viewpoint on",
                  "the first expired sample after a known return need not wait for another menu");
            Check(!feed.Send(Frame(lost + 309), controls) && feed.Send(Frame(lost + 310), controls),
                  "a fresh first-person blend still takes 300 ms");
        } else {
            Check(!feed.Send(Frame(lost + 500), controls) &&
                      std::find(game.requests.begin(), game.requests.end(), "viewpoint on") == game.requests.end(),
                  "a later loss, menu press or stale return still allows the menu to open");
        }
    }
}

void ChangedLens() {
    Game game;
    game.first_person = true;
    bool changed = false;
    xr::BodyFeed feed([&](const std::string& request) {
        if (changed && request.starts_with("head sample")) {
            return std::string(R"({"ok": false, "expired": true, "same_camera": true})");
        }
        return game.Reply(request);
    });
    xr::ControllerFrame controls;
    controls.focused = true;
    std::string why;
    Check(feed.Begin(1000, 5000, why, true) && feed.Send(Frame(1000), controls), "headset starts in first person");
    game.requests.clear();
    changed = true;
    Check(!feed.Send(Frame(1100), controls) && game.requests.back() == "head begin 4900",
          "a changed lens on the same camera can request a new lease at once without forcing first person");
    changed = false;
    Check(feed.Send(Frame(1110), controls), "the next tracked frame uses the new lease");
    changed = true;
    Check(!feed.Send(Frame(1120), controls) && !feed.head_taken(), "a second loss cannot spin the camera lease every frame");
    changed = false;
    Check(!feed.Send(Frame(1600), controls) && !feed.head_taken() &&
              std::find(game.requests.begin(), game.requests.end(), "viewpoint on") == game.requests.end(),
          "repeated loss retains the normal wait for a menu");
    feed.Return(1700);
    Check(!feed.Send(Frame(1700), controls) && feed.Send(Frame(2000), controls), "ordinary return still allows camera blend");
    controls.input.left.active = controls.input.left.menu = true;
    changed = true;
    Check(!feed.Send(Frame(2100), controls) && !feed.head_taken(), "a menu press takes priority over a lens change");
}

void FirstPerson() {
    Game game;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame controllers;
    controllers.focused = true;
    std::string why;
    Check(feed.Begin(1000, 5000, why, true) && game.requests.size() == 2 && !feed.head_taken(), "a session that wants first person");
    game.menu_open = true;
    Check(!feed.Send(Frame(1000), controllers) && !feed.head_taken(), "waits for exploration");
    game.menu_open = false;
    Check(!feed.Send(Frame(1300), controllers) && game.requests[game.requests.size() - 2] == "viewpoint on" && !feed.Send(Frame(1590), controllers),
          "then lets the game move its camera");
    Check(feed.Send(Frame(1600), controllers) && feed.head_taken(), "and takes the head as soon as that is over");
}

void InterruptedBlend() {
    for (const bool notified : {false, true}) {
        Game game;
        xr::BodyFeed feed(game.Ask());
        xr::ControllerFrame controls;
        controls.focused = true;
        std::string why;
        Check(feed.Begin(1000, 5000, why, true) && !feed.Send(Frame(1000), controls),
              "start a camera blend before the game can take a head");
        const auto back = notified ? 1200u : 1550u;
        if (notified) {
            feed.Return(back);  // an entire menu between two attempts to acquire the head
        } else {
            game.menu_open = true;
            Check(!feed.Send(Frame(1300), controls), "first person is refused at the end of the initial blend");
            game.menu_open = false;
        }
        Check(!feed.Send(Frame(back), controls) && !feed.Send(Frame(back + 299), controls) && !feed.head_taken(),
              "a new camera cannot borrow the blend time of an interrupted one");
        Check(feed.Send(Frame(back + 300), controls) && feed.head_taken(), "resume as soon as the new blend finishes");
    }
}

void Turning() {
    Game game;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame controllers;
    controllers.focused = true;
    controllers.pose.left.grip = controllers.pose.right.grip = {true, true, {{}, {0, 1.2f, -0.5f}}};
    controllers.input.left.active = controllers.input.right.active = true;
    controllers.input.right.stick_x = 1;
    std::string why;
    feed.Begin(1000, 5000, why, true);
    game.menu_open = true;
    feed.Send(Frame(1000), controllers);
    Check(Sent(game, "pad xr") == "pad xr sample 5 1000 0 0 32767 0", "without first person the right stick is the game's");
    game.menu_open = false;
    controllers.input.right.stick_x = 0;
    for (std::uint64_t at = 1300; at < 1700; at += 50) feed.Send(Frame(at), controllers);
    controllers.input.right.stick_x = 1;
    controllers.input.left.stick_y = 1;
    for (std::uint64_t at = 1700; at < 1800; at += 10) feed.Send(Frame(at), controllers);
    Check(Sent(game, "pad xr") == "pad xr sample 5 1790 0 32767 0 0", "in first person it stays with the mod: " + Sent(game, "pad xr"));
    Check(Sent(game, "head") == "head sample 6 1790 179 0 0 0 1 0 0 0 45" &&
              Sent(game, "arms").starts_with("arms sample 7 1790 0 0 -0.1 0 0 0 1 0 -0.5 -0.5 "),
          "and turns the player once, by 45 degrees to the right, with the head and the hands: " + Sent(game, "head") + " / " + Sent(game, "arms"));

    auto aside = Frame(1800);
    for (auto& view : aside.views) view.pose.position.x += 0.4f;
    for (; aside.view_tick < 2800; aside.view_tick += 100) feed.Send(aside, controllers);
    const auto walked = Sent(game, "head");
    aside.view_epoch = 1;
    feed.Send(aside, controllers);
    Check(!walked.ends_with(" 0 0 0 45") && Sent(game, "head").ends_with(" 0 0 0 45"),
          "walking brings the body under the head, and a new centre has it there: " + walked + " / " + Sent(game, "head"));
}

// The right hand at its ear presses the D-pad with its stick, and the turn does not see that stick. The left one goes on walking.
void Ears() {
    Game game;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame controllers;
    controllers.focused = true;
    controllers.input.left.active = controllers.input.right.active = true;
    const core::Pose ear[]{{{}, {-0.14f, 1.66f, 0.07f}}, {{}, {0.14f, 1.66f, 0.07f}}};  // beside the head at 1.7 m
    const core::Pose rest[]{{{}, {-0.2f, 1.2f, -0.5f}}, {{}, {0.2f, 1.2f, -0.5f}}};
    const auto hands = [&](const core::Pose (&where)[2]) {
        controllers.pose.left.grip = {true, true, where[0]};
        controllers.pose.right.grip = {true, true, where[1]};
    };
    std::uint64_t at = 1000;
    const auto frames = [&](int count) { while (count--) feed.Send(Frame(at += 10), controllers); };
    const auto pad = [&](const char* keys) { return "pad xr sample 5 " + std::to_string(at) + keys; };
    std::string why;
    hands(rest);
    feed.Begin(at, 60000, why, true);
    frames(80);
    Check(feed.head_taken(), "in first person the controls are the world's");

    hands(ear);
    frames(5);
    controllers.input.left.stick_y = 1;
    controllers.input.right.stick_x = 1;
    frames(5);
    // 100 ms after the hands came: the left stick walks, the right one presses right, and the right hand's short press of the
    // scanner (LB) goes on.
    Check(Sent(game, "pad xr") == pad(" 0 32767 0 0 264 0 0") && Sent(game, "head").ends_with(" 0 0 0"),
          "at the left ear the stick walks, at the right ear the hand asks for the scanner and its stick presses right, and "
          "nothing turns: " + Sent(game, "pad xr") + " / " + Sent(game, "head"));
    controllers.input.right.stick_x = 0;
    controllers.input.right.stick_y = -1;
    frames(5);
    Check((Buttons(game) & (0xF | 0x200)) == core::kPadDown,
          "the right stick pushed down at the right ear presses down and does not crouch: " + Sent(game, "pad xr"));
    controllers.input.right.stick_y = 0;
    controllers.input.right.stick_x = 1;
    frames(5);
    hands(rest);
    frames(5);
    Check(Sent(game, "pad xr") == pad(" 0 32767 0 0") && Sent(game, "head").ends_with(" 0 0 0"),
          "leaving them with the sticks pushed lets go, walks on and does not turn: " + Sent(game, "pad xr") + " / " + Sent(game, "head"));
    controllers.input.left.stick_y = controllers.input.right.stick_x = 0;
    frames(5);
    controllers.input.left.stick_y = controllers.input.right.stick_x = 1;
    frames(5);
    Check(Sent(game, "pad xr") == pad(" 0 32767 0 0") && Sent(game, "head").ends_with(" 0 0 0 45"),
          "away from them the sticks walk and turn: " + Sent(game, "pad xr") + " / " + Sent(game, "head"));
}

// Bending the knees presses the game's crouch button once, and straightening them presses it again. A crouch of the stick is
// left alone, and so is a game that does not say, or one that has no first person to give.
void Crouching() {
    constexpr int kRightShoulder = 0x200;
    Game game;
    game.crouched = false;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame controllers;
    controllers.focused = true;
    controllers.pose.right.grip = {true, true, {{}, {0.2f, 1.2f, -0.5f}}};
    controllers.input.right.active = true;
    std::uint64_t at = 1000;
    float height = 1.7f;
    // How many of the next frames of 10 ms press the right shoulder button.
    const auto frames = [&](int count) {
        int held = 0;
        while (count--) {
            auto frame = Frame(at += 10);
            for (auto& view : frame.views) view.pose.position.y = height;
            feed.Send(frame, controllers);
            held += (Buttons(game) & kRightShoulder) != 0;
        }
        return held;
    };
    std::string why;
    feed.Begin(at, 600000, why, true);
    Check(frames(80) == 0 && feed.head_taken(), "in first person with the head at rest nothing is pressed");

    height = 1.3f;
    Check(frames(10) == 10, "a head 40 cm down presses the crouch button at once");
    game.crouched = true;
    Check(frames(30) == 5, "for 150 ms, and not again while it stays down");
    height = 1.5f;
    Check(frames(50) == 0, "a head that rises 20 cm is still down");
    height = 1.7f;
    Check(frames(10) == 10, "a head that comes up presses it again");
    game.crouched = false;
    Check(frames(300) == 5, "for 150 ms, and then leaves it be");

    game.crouched = true;  // the stick has crouched the player, with the head up in the room
    controllers.input.right.stick_y = -1;
    Check(frames(30) == 30, "the stick pushed down is the crouch button, as it was");
    controllers.input.right.stick_y = 0;
    Check(frames(300) == 0 && game.crouched, "and a crouch of the stick is not undone when it is let go");

    game.crouched = false;
    frames(2);
    height = 1.3f;
    Check(frames(3) == 3, "a head that goes down again presses the button");
    game.refused = game.ended = "head";  // a menu comes up while it is pressed
    frames(1);
    Check(frames(20) == 0, "and the button is let go at once when the game has taken the head, since a menu has no crouch");
    game.refused = game.ended = "";
    height = 1.7f;  // up again in the room while the game has the head
    game.crouched = true;
    int stood = 0;
    for (int frame = 0; frame < 400 && !stood; ++frame) stood = frames(1);
    Check(feed.head_taken() && stood == 1, "the head's crouch is stood up once the game gives the head back");
    game.crouched = false;
    frames(300);

    game.crouched.reset();  // a game that does not say, from the next reply on
    frames(1);
    height = 1.2f;
    Check(frames(150) == 0, "a head that goes down where the game does not say whether it is crouched presses nothing");
    height = 1.7f;
    Check(frames(150) == 0, "nor does one that comes up");
    game.crouched = true;
    Check(frames(150) == 0, "and when the game does say, long after, there is no edge left to press for");

    game.refused = game.ended = "head";  // a menu: the game has taken the head and the controls are its own
    frames(1);
    Check(!feed.head_taken(), "the game ended the head");
    height = 1.3f;
    Check(frames(150) == 0, "a head that goes down where the game has no first person presses nothing");
    height = 1.7f;
    Check(frames(150) == 0, "nor does one that comes up");
    game.refused = game.ended = "";
    Check(frames(400) == 0 && feed.head_taken(), "and the edges that came and went in a menu are not pressed when it is over");
}

// A feed in first person, with a head that stands at 1.7 m until `height` says otherwise and a game that is standing.
struct Knees {
    Game game;
    xr::BodyFeed feed{game.Ask()};
    xr::ControllerFrame controllers;
    std::uint64_t at = 1000;
    float height = 1.7f;

    Knees() {
        game.crouched = false;
        controllers.focused = true;
        controllers.pose.right.grip = {true, true, {{}, {0.2f, 1.2f, -0.5f}}};
        controllers.input.right.active = true;
        std::string why;
        feed.Begin(at, 600000, why, true);
    }
    // How many of the next frames of 10 ms press the right shoulder button.
    int Frames(int count) {
        constexpr int kRightShoulder = 0x200;
        int held = 0;
        while (count--) {
            auto frame = Frame(at += 10);
            for (auto& view : frame.views) view.pose.position.y = height;
            feed.Send(frame, controllers);
            held += (Buttons(game) & kRightShoulder) != 0;
        }
        return held;
    }
};

// While the panel holds the game's controls, bending the knees presses nothing. The head is still followed all the while, so
// what it did meanwhile is answered once the panel lets go, as it is after a menu.
void Holding() {
    Knees knees;
    auto& game = knees.game;
    auto& feed = knees.feed;
    auto& height = knees.height;
    const auto frames = [&](int count) { return knees.Frames(count); };
    Check(frames(80) == 0 && feed.head_taken(), "in first person with the head at rest nothing is pressed");

    feed.Hold(true);
    height = 1.3f;
    Check(frames(150) == 0 && feed.head_taken(), "a head 40 cm down presses nothing while the panel is open, and the game keeps the head");
    feed.Hold(false);
    Check(frames(10) == 10, "but it is answered once the panel lets go");
    game.crouched = true;
    Check(frames(30) == 5, "for 150 ms, and not again while it stays down");

    feed.Hold(true);
    height = 1.7f;
    Check(frames(150) == 0, "a head that comes up while the panel is open presses nothing either");
    feed.Hold(false);
    Check(frames(10) == 10, "and the game is stood up once the panel lets go");
    game.crouched = false;
    Check(frames(300) == 5, "for 150 ms, and then leaves it be");

    feed.Hold(true);
    height = 1.3f;
    frames(30);
    height = 1.5f;  // 20 cm up: still down for the head, which was followed all along
    frames(20);
    feed.Hold(false);
    Check(frames(10) == 10, "a head that went down while the panel was open is still down when it lets go, as the head sees it");
    game.crouched = true;
    height = 1.7f;
    frames(300);

    feed.Hold(true);
    height = 1.3f;
    frames(30);
    height = 1.7f;
    frames(30);
    feed.Hold(false);
    game.crouched = false;
    Check(frames(300) == 0, "a head that went down and came up again within the panel is not pressed for when it is over");
}

// The fit sets how far down the head goes before the player crouches, and how far it comes back to stand: 10 cm less.
void CrouchDepth() {
    // The frames that press the crouch button, of 40 with the head `down` metres below where it began.
    const auto pressed = [](float depth, float down) {
        Knees knees;
        knees.feed.SetCrouchDepth(depth);
        knees.Frames(80);
        knees.height = 1.7f - down;
        return knees.Frames(40);
    };
    Check(pressed(0.25f, 0.3f) > 0, "a head 30 cm down crouches the player at the standard depth of 25 cm");
    Check(pressed(0.4f, 0.3f) == 0, "but not when the depth is 40 cm");
    Check(pressed(0.4f, 0.45f) > 0, "though one 45 cm down does");
    Check(pressed(0.15f, 0.2f) > 0 && pressed(0.25f, 0.2f) == 0, "a shallow one, 20 cm, crouches at 15 cm and not at 25");
}

// The fit's turn is the one that the game is sent: each push of the stick turns the player that far.
void TurningFit() {
    Game game;
    game.first_person = true;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame controllers;
    controllers.focused = true;
    controllers.pose.left.grip = controllers.pose.right.grip = {true, true, {{}, {0, 1.2f, -0.5f}}};
    controllers.input.left.active = controllers.input.right.active = true;
    std::string why;
    feed.Begin(1000, 5000, why, true);
    feed.SetTurn(90);
    for (std::uint64_t at = 1000; at < 1500; at += 50) feed.Send(Frame(at), controllers);
    Check(feed.head_taken() && Sent(game, "head").ends_with(" 0 0 0"), "in first person, not yet turned");
    controllers.input.right.stick_x = 1;
    for (std::uint64_t at = 1500; at < 1600; at += 10) feed.Send(Frame(at), controllers);
    Check(Sent(game, "head").ends_with(" 0 0 0 90"), "one push turns the player by the fit's 90 degrees: " + Sent(game, "head"));
}

void ControllerLoss() {
    Game game;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame hands;
    hands.focused = true;
    auto& left = hands.input.left;
    auto& right = hands.input.right;
    left.active = right.active = true;
    std::string why;
    std::uint64_t now = 100;
    const auto press = [&] {
        feed.Send(Frame(now += 10), hands);
        return Buttons(game);
    };
    Check(feed.Begin(now, 5000, why) && !press() && !press(), "in the world with both controllers");
    left.secondary = true;
    Check(!press(), "start a tap with Y bound");
    left.secondary = false;
    left.secondary_inactive = right.click_inactive = true;
    left.primary = true;
    Check(press() == core::kPadX, "missing Y cannot draw even as X works on the same hand");
    left.secondary_inactive = right.click_inactive = false;
    left.primary = false;
    left.secondary = right.stick_click = true;
    Check(!press(), "restoring held Y and stick bindings neither jumps nor starts a tap");
    left.secondary = right.stick_click = false;
    Check(!press(), "release both before a real press");
    left.secondary = true;
    Check(!press(), "a possible tap of Y");
    left.active = false;
    right.stick_click = true;
    Check(press() == core::kPadA, "losing the left controller does not draw or prevent a jump");
    left.active = true;
    right.active = false;
    Check(!press(), "Y still held after reconnection stays quiet");
    right.active = true;
    left.secondary = false;
    Check(!press(), "the first release of Y and the returning held stick do nothing");
    right.stick_click = false;
    left.secondary = true;
    Check(!press(), "a fresh tap begins");
    left.secondary = false;
    right.active = false;
    Check(press() == core::kPadRight, "the left hand still draws without the right");
    left.active = false;
    Check(!press(), "the pulse ends if its own controller goes away");
}

void SwingTiming() {
    Game game;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame controllers;
    controllers.focused = controllers.input.right.active = true;
    controllers.pose.right.grip = {true, true, {{}, {0.2f, 1.2f, -0.2f}}};
    std::string why;
    Check(feed.Begin(1000, 5000, why), "start the throw with a live hand");
    // The runtime locates a grip every 11 ms. The game clock can repeat every third frame.
    constexpr std::uint64_t ticks[]{1000, 1016, 1016, 1031, 1047, 1047, 1062, 1078, 1094, 1094, 1109, 1125, 1125, 1141};
    for (int i = 0; i < 14; ++i) {
        auto frame = Frame(ticks[i]);
        frame.display_time = 9000000000LL + 11000000LL * i;
        controllers.input.right.squeeze = i < 11 ? 1.0f : 0.0f;
        controllers.pose.right.grip.pose.position.z = -0.2f - 0.033f * std::min(11, i);
        game.requests.clear();
        feed.Send(frame, controllers);
        const auto& arms = game.requests[1];
        if (i < 11) Check(arms.find(" swing") == std::string::npos, "not while closed");
        else Check(arms.find(" swing lost 1125 ") != std::string::npos,
                   "a continuous swing survives repeated game ticks and keeps its release time: " + arms);
    }
    feed.Hold(true);
    game.requests.clear();
    feed.Send(Frame(1156), controllers);
    Check(game.requests[1].find(" swing") == std::string::npos, "opening a panel cancels the waiting release");
}

void Driving() {
    Game game;
    game.vehicle = true;
    game.wheeled = true;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame c;
    c.focused = true;
    c.input.left = c.input.right = {.active = true, .squeeze = 1};
    c.pose.left.grip = {true, true, {{}, {-0.2f, 1.35f, -0.4f}}};
    c.pose.right.grip = {true, true, {{}, {0.2f, 1.35f, -0.4f}}};
    std::string why;
    Check(feed.Begin(100, 60000, why), "take the pad for a vehicle");
    std::uint64_t tick = 100;
    const auto turn = [&](float rise) {
        c.pose.left.grip.pose.position.y = 1.35f + rise;
        c.pose.right.grip.pose.position.y = 1.35f - rise;
        game.requests.clear();
        feed.Send(Frame(tick += 12), c);
        std::istringstream in(Sent(game, "pad xr"));
        std::string word;
        for (int n = 0; n < 5; ++n) in >> word;
        std::array<int, 7> out{};
        Check(static_cast<bool>(in >> out[0] >> out[1] >> out[2] >> out[3]), "the pad has four axes");
        in >> out[4] >> out[5] >> out[6];
        return out;
    };
    const std::array<int, 7> neutral{};
    turn(0);  // acquire the reports
    Check(turn(0) == neutral, "holding the wheel leaves both pedals up");
    Check(turn(0.005f) == neutral, "the wheel has a small dead zone");
    // OpenXR may deliver two samples during the same GetTickCount64 tick. The second arms report is stale.
    game.silent = true;
    tick -= 12;
    turn(0);
    game.silent = false;
    Check(turn(0.07f)[0] > 15000, "a duplicate game tick cannot recenter the held wheel");
    const auto half = turn(0.06f);
    Check(half[0] > 11000 && half[0] < 21500 && !half[1] && !half[4] && !half[5] && !half[6], "analog turn without throttle");
    Check(turn(0.12f)[0] > 31000 && turn(-0.12f)[0] < -31000, "lower the right hand to turn right and the left to turn left");
    c.input.left.squeeze = 0.53f;
    Check(turn(-0.12f)[0] < -31000, "easing the squeeze a little does not move the centre");
    c.input.left.squeeze = 0.34f;
    Check(turn(0.1f) == neutral, "open far enough to release");
    c.input.left.squeeze = 0.55f;
    turn(0);
    Check(turn(0.1f) == neutral, "press beyond the grip threshold to retake the wheel");
    c.input.left.squeeze = 1;
    turn(0);
    c.input.left.active = false;
    Check(turn(0.12f) == neutral, "an inactive controller cannot hold on to the wheel");
    c.input.left.active = true;
    turn(0);
    c.input.left.trigger = 0.47f;
    c.input.right.trigger = 0.26f;
    const auto pedals = turn(0);
    Check(pedals[5] == 120 && pedals[6] == 66, "the triggers are independent analog pedals");
    c.input.left.trigger = c.input.right.trigger = 0;
    c.input.left.stick_x = 0.55f;
    Check(turn(-0.12f)[0] > 15000, "the real stick wins");
    c.input.left.stick_x = 0;
    c.input.left.squeeze = 0;
    Check(turn(-0.12f) == neutral, "letting go with one hand releases the wheel");
    c.input.left.squeeze = 1;
    Check(turn(0.04f) == neutral && turn(-0.06f)[0] < -21000, "grasp again at the new resting angle");
    c.pose.left.grip.tracked = false;
    Check(turn(0) == neutral, "a lost hand cannot steer or press a pedal");
    c.pose.left.grip.tracked = true;
    Check(turn(0) == neutral, "tracking returns at neutral");
    c.pose.left.grip.pose.position.z = 0.22f;
    Check(turn(0.1f) == neutral, "a hand behind the head cannot steer");
    c.pose.left.grip.pose.position.z = -0.4f;
    c.pose.left.grip.pose.position.x = 0.17f;
    Check(turn(0.09f) == neutral, "hands together cannot steer");
    c.pose.left.grip.pose.position.x = -0.2f;
    turn(0);
    feed.Hold(true);
    Check(turn(0.1f) == neutral, "no wheel through the panel");
    feed.Hold(false);
    turn(0);
    c.focused = false;
    Check(turn(0.1f) == neutral, "focus loss immediately releases the wheel");
    c.focused = true;
    turn(0);
    turn(0);
    Check(turn(0.11f)[0] > 26000, "the driver may take the wheel again");
    tick += 1000;
    Check(turn(-0.09f) == neutral, "a long tracking gap cannot turn the wheel");
    game.silent = true;
    turn(0);
    Check(turn(0.1f) == neutral, "a stale reply cannot steer or turn the grips into pedals");
    game.silent = false;
    turn(0);
    turn(0);
    Check(turn(0.12f)[0] > 31000, "the wheel was steering before the action report disappeared");
    game.vehicle.reset();
    Check(turn(-0.12f) == neutral, "a missing action gives back the wheel immediately");
    c.input.left.stick_x = 0.45f;
    c.input.left.stick_y = 0.25f;
    const auto raw = xr::PadSticksFromFrame(c).left;
    c.input.right.trigger = 0.4f;
    const auto uncertain = turn(0.1f);
    Check(uncertain[0] == raw.x && uncertain[1] == raw.y && !uncertain[5] && uncertain[6] == 102,
          "briefly missing vehicle action preserves native thumbstick and a real pedal only");
    c.pose.right.grip.tracked = false;
    Check(!turn(0)[6], "loss of tracking stops a pedal with the action still missing");
    c.pose.right.grip.tracked = true;
    Check(!turn(0)[6], "a held trigger cannot restore a pedal on tracking return");
    c.input.right.trigger = 0;
    Check(!turn(0)[6], "the game receives a physical release");
    c.input.right.trigger = 0.4f;
    Check(turn(0)[6] == 102, "a fresh physical press restores the pedal");
    c.input.right.trigger = 0;
    c.input.left.stick_x = c.input.left.stick_y = 0;
    game.vehicle = false;
    turn(0);
    const auto foot = turn(-0.1f);
    Check(!foot[0] && foot[5] == 255 && foot[6] == 255, "on foot again the grips take the straps");
}

// The game may skip some answers in a row. The hand on the gun keeps its aim meanwhile, but not for long.
void SilentGun() {
    for (const std::uint64_t silence : {150, 250}) {
        Game game;
        xr::BodyFeed feed(game.Ask());
        xr::ControllerFrame controllers;
        controllers.focused = true;
        std::string why;
        Check(feed.Begin(100, 60000, why) && feed.Send(Frame(100), controllers), "the head joins");
        controllers.input.left = controllers.input.right = {.active = true, .squeeze = 1};
        game.armed = game.aimed = true;
        for (std::uint64_t tick = 110; tick <= 200; tick += 10) feed.Send(Frame(tick), controllers);
        Check(Triggers(game) == std::pair(255, 0), "the left hand on the gun aims it");
        game.silent = true;
        for (std::uint64_t tick = 210; tick <= 200 + silence; tick += 10) feed.Send(Frame(tick), controllers);
        Check(Triggers(game) == std::pair(silence < 200 ? 255 : 0, 0), "the hands keep the gun's aim for 0.2 s of silence and no longer");
    }
}

void Refusal() {
    Game game;
    game.refused = "pad xr";
    std::string why;
    {
        xr::BodyFeed feed(game.Ask());
        Check(!feed.Begin(100, 5000, why) && why.find("busy") != std::string::npos, "a refusal says why");
    }
    Check(game.requests == std::vector<std::string>{"pad xr begin 5000"}, "a feed that never began ends quietly");
}

}  // namespace

int main() {
    ControllerLoss();
    Straps();
    Driving();
    OneFrame();
    AHandNearTheFloor();
    Menu();
    FirstPerson();
    ReturnBeforeExpiry();
    ChangedLens();
    InterruptedBlend();
    Turning();
    Ears();
    Crouching();
    Holding();
    CrouchDepth();
    TurningFit();
    SwingTiming();
    SilentGun();
    Refusal();
}
