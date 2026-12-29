// Check the exact pad sample paired with the first changed action report.
#include "core/ideas.h"
#include "vehicle_player.h"

namespace {

void Board(bool pedals) {
    Player player(walking);
    player.Support();
    if (pedals) {
        player.hands.input.left.trigger = .4f;
        player.hands.input.right.trigger = .8f;
    }
    // The support grip must not become a full brake or reverse on the first frame on board.
    player.Step(riding, pedals ? "0 0 0 0 0 102 204" : "0 0 0 0");
}

void NoActionAfterSupport() {
    Player player(walking);
    player.Support();
    // A new reply without a player action cannot turn an earlier support grip into a full brake.
    constexpr auto missing = R"({"ok": true, "near": [false, false]})";
    player.Step(missing, "0 0 0 0");
    player.hands.input.left.trigger = .4f;
    player.Step(missing, "0 0 0 0 0 102 0");
    player.Step(riding, "0 0 0 0 0 102 0");
}

void LoseSupport(const char* action) {
    Player player(walking);
    player.Support();
    player.hands.pose.left.grip.tracked = false;
    player.Step(action, "0 0 0 0");
}

void Leave(const char* action, bool stick = false) {
    Player player(riding);
    player.hands.input.left.squeeze = player.hands.input.right.squeeze = 1;
    player.Step(riding, "0 0 0 0");
    player.hands.pose.left.grip.pose.position.y += .12f;
    player.hands.pose.right.grip.pose.position.y -= .12f;
    player.Step(riding, "32767 0 0 0");
    if (stick) player.hands.input.left.stick_x = -.425f;
    // Keep the wheel turned. Only a real stick can walk on leaving the vehicle.
    player.Step(action, stick ? "-16384 0 0 0" : "0 0 0 0");
}

void MissingRideAction() {
    const auto no_action = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false})";
    Player player(riding);
    auto& left = player.hands.input.left;
    auto& right = player.hands.input.right;
    left.squeeze = right.squeeze = 1;
    player.Step(riding, "0 0 0 0");
    left.stick_x = -.425f;
    player.Step(no_action, "-13926 0 0 0");
    // A confirmed exit immediately gets the walking reach even inside the short carry-over window.
    player.Step(walking, "-16384 0 0 0");
    left.stick_x = -0.5f;
    player.Step(riding, "-16384 0 0 0");  // the confirmed truck's first sample does not inherit walking reach
    left.stick_x = -.425f;
    right.trigger = .4f;
    player.Step(no_action, "-13926 0 0 0 0 0 102");
    player.hands.pose.right.grip.tracked = false;
    for (int sample = 0; sample < 5; ++sample) player.Step(no_action, "-13926 0 0 0");
    player.Step(no_action, "-16384 0 0 0");  // the ride timeout must not resurrect an untracked pedal
    player.hands.pose.right.grip.tracked = true;
    player.Step(no_action, "-16384 0 0 0");
    right.trigger = 0;
    player.Step(no_action, "-16384 0 0 0");
    right.trigger = .4f;
    player.Step(no_action, "-16384 0 0 0 0 0 102");
}

void CoffinBoard() {
    Player player(walking);
    auto& left = player.hands.input.left;
    auto& right = player.hands.input.right;
    // Even the first board report must drop the walking boost.
    left.stick_x = .5f;
    player.Step(coffin, "16384 0 0 0");
    left.stick_x = 0;
    left.squeeze = right.squeeze = 1;
    player.Step(coffin, "0 0 0 0");
    player.hands.pose.left.grip.pose.position.y += .12f;
    player.hands.pose.right.grip.pose.position.y -= .12f;
    player.Step(coffin, "0 0 0 0");
    left.stick_x = .125f;  // a small correction inside the usual wheel takeover threshold
    left.stick_y = -.5f;
    left.trigger = .4f;
    right.trigger = .8f;
    right.stick_x = 1;
    player.Step(coffin, "4096 -16384 0 0 0 102 204");
    player.tick -= 16;
    player.Step(R"({"ok": false, "stale": true})", "4096 -16384 0 0 0 102 204");
    left.stick_y = left.trigger = right.trigger = right.stick_x = 0;
    player.Step(coffin, "4096 0 0 0");
    left.stick_x = 0;
    left.stick_y = .425f;
    player.Step(coffin, "0 13926 0 0");
    player.Step(walking, "0 16384 0 0");  // a forward stick held across dismount keeps its direction
    left.squeeze = right.squeeze = 0;
    left.stick_y = 0;
    player.Step(walking, "0 0 0 0");
    left.stick_y = 1;
    player.Step(walking, "0 32767 0 0");  // a fresh forward press also stays forward
}

void BoardView() {
    Player player(coffin);
    player.lean = .25f;
    player.hands.input.left.stick_x = .5f;
    for (int frame = 0; frame < 10; ++frame) player.Step(coffin, "16384 0 0 0");
    if (!player.head.ends_with(" 0.25 0 0")) {
        std::fprintf(stderr, "board: steering should keep a 25 cm lean, got [%s]\n", player.head.c_str());
        ++failures;
    }
    player.hands.input.right.stick_x = 1;
    player.Step(coffin, "16384 0 0 0");
    if (!player.head.ends_with(" 45")) {
        std::fprintf(stderr, "board: snap turn should still turn the view, got [%s]\n", player.head.c_str());
        ++failures;
    }
    player.hands.input.left.stick_x = -.425f;
    player.Step(R"({"ok": true, "vehicle": false, "board": true})", "-16384 0 0 0");
}

void LeaveCoffinBoard() {
    Player player(coffin);
    player.Step(coffin, "0 0 0 0");  // enter world controls before pressing X
    auto& left = player.hands.input.left;
    auto& right = player.hands.input.right;
    left.squeeze = right.squeeze = 1;
    left.primary = true;
    player.Step(coffin, "0 0 0 0 16384 0 0");
    left.primary = false;
    // X starts the exit animation and the board camera marker disappears while action 14 remains.
    player.Step(unknown_ride, "0 0 0 0");
    player.Step(unknown_ride, "0 0 0 0");
    player.hands.pose.left.grip.pose.position.y += .12f;
    player.hands.pose.right.grip.pose.position.y -= .12f;
    player.Step(unknown_ride, "0 0 0 0");
    left.stick_x = .125f;
    left.stick_y = -.5f;
    player.Step(unknown_ride, "4096 -16384 0 0");
    left.stick_x = left.stick_y = 0;
    player.Step(walking, "0 0 0 0");
    player.Step(riding, "0 0 0 0");
    player.Step(riding, "0 0 0 0");
    player.hands.pose.left.grip.pose.position.y -= .12f;
    player.hands.pose.right.grip.pose.position.y += .12f;
    player.Step(riding, "-32768 0 0 0");
}

void WheeledHandoff() {
    Player player(walking);
    auto& left = player.hands.input.left;
    auto& right = player.hands.input.right;
    auto& l = player.hands.pose.left.grip.pose.position;
    auto& r = player.hands.pose.right.grip.pose.position;
    left.squeeze = right.squeeze = 1;
    left.stick_x = .125f;
    player.Step(unknown_ride, "4096 0 0 0");  // boarding with two held grips cannot press either pedal
    left.stick_x = 0;
    player.Step(unknown_ride, "0 0 0 0");
    l.y += .12f;
    r.y -= .12f;
    right.trigger = .4f;
    player.Step(unknown_ride, "0 0 0 0 0 0 102");
    right.trigger = 0;
    player.Step(riding, "0 0 0 0");  // the first confirmed camera may arrive with both hands tilted
    player.Step(riding, "0 0 0 0");
    l.y -= .12f;
    r.y += .12f;
    player.Step(riding, "-32768 0 0 0");

    left.stick_x = .125f;
    left.trigger = .4f;
    player.Step(unknown_ride, "4096 0 0 0 0 102 0");  // losing the camera marker drops the wheel on this very sample
    left.stick_x = left.trigger = 0;
    player.feed.Return(player.tick);
    player.hands.focused = false;
    player.Step(unknown_ride, "0 0 0 0");
    player.hands.focused = true;
    player.Step(unknown_ride, "0 0 0 0");
    player.Step(riding, "0 0 0 0");
    player.Step(riding, "0 0 0 0");
    l.y += .12f;
    r.y -= .12f;
    player.Step(riding, "32767 0 0 0");
    player.Step(walking, "0 0 0 0");  // no lingering wheel or grip pedals in the first walking sample
}

void LosePedalTracking() {
    Player player(riding);
    auto& left = player.hands.input.left;
    auto& right = player.hands.input.right;
    left.trigger = .4f;
    right.trigger = .8f;
    player.Step(riding, "0 0 0 0 0 102 204");
    player.hands.pose.right.grip.tracked = false;
    player.Step(riding, "0 0 0 0 0 102 0");
    player.Step(unknown_ride, "0 0 0 0 0 102 0");
    player.hands.pose.right.grip.tracked = true;
    player.Step(riding, "0 0 0 0 0 102 0");
    right.trigger = 0;
    player.Step(riding, "0 0 0 0 0 102 0");
    right.trigger = .8f;
    player.Step(riding, "0 0 0 0 0 102 204");
}

void TruckLever() {
    Player player(truck);
    auto& grip = player.hands.input.right.squeeze;
    auto& hand = player.hands.pose.right.grip.pose.position;
    hand = {.27f, 1.08f, -.25f};
    player.Step(truck, "0 0 0 0");
    grip = 1;
    player.Step(truck, "0 0 0 0");
    const auto tick = player.feed.TakeTicks();
    if (!tick.right.ms || tick.left.ms || player.feed.TakeTicks().right.ms) {
        std::fprintf(stderr, "lever needs one pickup tick on the right only\n");
        ++failures;
    }
    hand.x += .009f;
    player.Step(truck, "0 0 0 0");
    hand.x = .33f;
    player.Step(truck, "12511 0 0 0");  // 6 cm gives a partial turn
    grip = .46f;
    hand.x = .47f;
    player.Step(truck, "32767 0 0 0");
    player.lean = .18f;  // the head is free to look around
    player.hands.input.right.trigger = .4f;
    player.Step(truck, "32767 0 0 0 0 0 102");
    player.hands.input.right.trigger = 0;
    player.hands.input.left.trigger = .8f;
    hand.x = .07f;
    player.Step(truck, "-32768 0 0 0 0 204 0");
    player.hands.input.left.trigger = 0;
    grip = 0;
    player.Step(truck, "0 0 0 0");
    if (player.feed.TakeTicks().right.ms) ++failures;
}

// A handle sample can be missing for a frame while the truck moves. The closed hand waits for it for a moment, and a
// hand that closed in the air long ago cannot catch the lever when it passes through later.
void TruckLeverWaitsForTheHandle() {
    constexpr auto no_handle = R"({"ok": true, "weapon": false, "vehicle": true, "board": false, "truck": true, "bare": false})";
    for (const int missing : {1, 12}) {
        Player player(truck);
        auto& hand = player.hands.pose.right.grip.pose.position;
        hand = {.27f, 1.08f, -.25f};
        player.Step(truck, "0 0 0 0");
        player.hands.input.right.squeeze = 1;
        for (int i = 0; i < missing; ++i) player.Step(no_handle, "0 0 0 0");
        if (player.feed.TakeTicks().right.ms) {
            std::fprintf(stderr, "lever: no pickup without the handle\n");
            ++failures;
        }
        player.Step(truck, "0 0 0 0");
        if (bool(player.feed.TakeTicks().right.ms) != (missing == 1)) {
            std::fprintf(stderr, "lever: %d missing samples, the closed hand %s\n", missing, missing == 1 ? "never caught" : "caught late");
            ++failures;
        }
    }
}

// Closing the hand while the thumb still holds the stick is no catch, but the hand was open before it, and releasing
// the stick over the lever must not ask for another opening.
void TruckLeverKeepsTheOpenHandAcrossTheStick() {
    Player player(truck);
    auto& hand = player.hands.pose.right.grip.pose.position;
    auto& left = player.hands.input.left;
    hand = {.27f, 1.08f, -.25f};
    player.Step(truck, "0 0 0 0");
    left.stick_x = -.425f;
    player.Step(truck, "-16384 0 0 0");
    player.hands.input.right.squeeze = 1;
    player.Step(truck, "-16384 0 0 0");
    left.stick_x = 0;
    player.Step(truck, "0 0 0 0");
    if (!player.feed.TakeTicks().right.ms) {
        std::fprintf(stderr, "lever: the hand opened before the stick and closed over the lever, and it did not catch\n");
        ++failures;
    }
}

// At 90 Hz two poses share one game tick. A repeated sample cannot start an opening, but it cannot end one either.
void TruckLeverSurvivesARepeatedSampleUnderTheStick() {
    Player player(truck);
    auto& hand = player.hands.pose.right.grip.pose.position;
    auto& left = player.hands.input.left;
    hand = {.27f, 1.08f, -.25f};
    player.Step(truck, "0 0 0 0");
    left.stick_x = -.425f;
    player.Step(truck, "-16384 0 0 0");
    player.hands.input.right.squeeze = 1;
    player.Step(truck, "-16384 0 0 0");
    player.tick -= 16;
    player.Step(R"({"ok": false, "stale": true})", "-16384 0 0 0");
    left.stick_x = 0;
    player.Step(truck, "0 0 0 0");
    if (!player.feed.TakeTicks().right.ms) {
        std::fprintf(stderr, "lever: a repeated sample under the stick took away the opening\n");
        ++failures;
    }
}

// The right hand is open before it closes on the wheel. Letting go of the wheel with the left hand first and coming down to the
// lever with the right one closed is not a grip on the lever.
void TruckLeverIsNotCaughtFromTheWheel() {
    Player player(truck);
    auto& hand = player.hands.pose.right.grip.pose.position;
    auto& left = player.hands.input.left;
    hand = {.20f, 1.35f, -.40f};
    left.squeeze = 1;
    player.Step(truck, "0 0 0 0");
    player.hands.input.right.squeeze = 1;
    player.Step(truck, "0 0 0 0");
    left.squeeze = 0;
    hand = {.27f, 1.08f, -.25f};
    player.Step(truck, "0 0 0 0");
    player.Step(truck, "0 0 0 0");
    if (player.feed.TakeTicks().right.ms) {
        std::fprintf(stderr, "lever: the grip on the wheel became a grip on the lever\n");
        ++failures;
    }
}

// In the headset the lever let go by itself (2026-12-21, 09:12 to 09:15 of the recording). A closed hand keeps it through a
// frame without the left hand, a late reply, a thumb that rests on the stick, a long reach and a grip loosened by the trigger.
void TruckLeverStaysUntilTheHandOpens() {
    enum Trouble { LeftLost, RightLost, Late, NoHandle, NoTruck, Thumb, Far, Loose };
    constexpr auto no_handle = R"({"ok": true, "weapon": false, "vehicle": true, "board": false, "truck": true, "bare": false})";
    for (const auto trouble : {LeftLost, RightLost, Late, NoHandle, NoTruck, Thumb, Far, Loose}) {
        Player player(truck);
        auto& hand = player.hands.pose.right.grip;
        auto& right = player.hands.input.right;
        auto& left = player.hands.input.left;
        hand.pose.position = {.27f, 1.07f, -.25f};
        player.Step(truck, "0 0 0 0");
        right.squeeze = 1;
        player.Step(truck, "0 0 0 0");
        hand.pose.position.x += .20f;
        player.Step(truck, "32767 0 0 0");
        const char* report = truck;
        const char* during = "32767 0 0 0";
        switch (trouble) {
        case LeftLost: player.hands.pose.left.grip.tracked = false; break;
        case RightLost: hand.tracked = false; break;
        case Late: player.tick += 200; break;
        case NoHandle: report = no_handle; player.tick += 90; break;
        case NoTruck: report = riding; during = "0 0 0 0"; break;
        case Thumb: left.stick_x = -.18f; break;
        case Far: hand.pose.position.y += .38f; hand.pose.position.x += .30f; break;
        case Loose: right.squeeze = .28f; break;
        }
        // A late reply can cost one neutral sample, never the grip. A lost hand costs none (truck_lever_tests.cpp).
        const bool blink = trouble == Late || trouble == NoHandle;
        player.Step(report, blink ? "0 0 0 0" : during);
        player.Step(report, during);
        player.hands.pose.left.grip.tracked = hand.tracked = true;
        left.stick_x = 0;
        right.squeeze = 1;
        hand.pose.position = {.47f, 1.07f, -.25f};
        player.Step(truck, trouble == NoTruck ? "0 0 0 0" : "32767 0 0 0");
        player.Step(truck, "32767 0 0 0");
        right.squeeze = 0;
        player.Step(truck, "0 0 0 0");
    }
}

// The right thumb sits on the turn stick of the same hand. A turn moves the hand in the body's frame when the player leans, and
// that is no movement of the hand on the lever.
void TruckLeverSurvivesATurn() {
    for (const float pushed : {0.f, .20f}) {
        Player player(truck);
        player.lean = .25f;
        player.depth = -.15f;
        auto& hand = player.hands.pose.right.grip.pose.position;
        auto& right = player.hands.input.right;
        player.Step(truck, "0 0 0 0");
        hand = {.27f, 1.07f, -.25f};
        player.Step(truck, "0 0 0 0");
        right.squeeze = 1;
        player.Step(truck, "0 0 0 0");
        hand.x += pushed;
        const char* steering = pushed ? "32767 0 0 0" : "0 0 0 0";
        player.Step(truck, steering);
        right.stick_x = 1;
        player.Step(truck, steering);
        right.stick_x = 0;
        player.Step(truck, steering);
        player.Step(truck, steering);
        right.squeeze = 0;
        player.Step(truck, "0 0 0 0");
    }
}

// A, B, Y and the stick clicks belong to the same driver. Only X and the menu button take the hand off the lever.
void TruckLeverSurvivesAButton() {
    using Button = bool xr::HandInput::*;
    struct Press { bool right; Button button; const char* keys; };
    for (const auto& press : {Press{true, &xr::HandInput::secondary, " 8192 0 0"}, {true, &xr::HandInput::stick_click, " 4096 0 0"},
                              {false, &xr::HandInput::stick_click, " 64 0 0"}}) {
        Player player(truck);
        player.Step(truck, "0 0 0 0");
        auto& hand = player.hands.pose.right.grip.pose.position;
        hand = {.27f, 1.07f, -.25f};
        player.Step(truck, "0 0 0 0");
        player.hands.input.right.squeeze = 1;
        player.Step(truck, "0 0 0 0");
        hand.x += .20f;
        player.Step(truck, "32767 0 0 0");
        auto& pressed = (press.right ? player.hands.input.right : player.hands.input.left).*press.button;
        pressed = true;
        player.Step(truck, (std::string("32767 0 0 0") + press.keys).c_str());
        pressed = false;
        player.Step(truck, "32767 0 0 0");
    }
}

// The hand can close on the shaft under the cap, and a little further from both than a perfect grab.
void TruckLeverIsWideEnough() {
    for (const core::Vec3 at : {core::Vec3{.27f, .76f, -.25f}, {.45f, .94f, -.25f}, {.27f, 1.12f, -.25f}, {.60f, .94f, -.25f}}) {
        Player player(truck);
        player.hands.pose.right.grip.pose.position = at;
        player.Step(truck, "0 0 0 0");
        player.hands.input.right.squeeze = 1;
        player.Step(truck, "0 0 0 0");
        if (bool(player.feed.TakeTicks().right.ms) == (at.x > .5f)) {
            std::fprintf(stderr, "lever: closing at %.2f %.2f %s\n", at.x, at.y, at.x > .5f ? "caught" : "never caught");
            ++failures;
        }
    }
}

void TruckCancel() {
    enum Stop { Tracking, Binding, Gap, Focus, Panel, Bike, Foot, Map, Exit, DuplicateRelease };
    for (const auto stop : {Tracking, Binding, Gap, Focus, Panel, Bike, Foot, Map, Exit, DuplicateRelease}) {
        Player player(truck);
        auto& hand = player.hands.pose.right.grip;
        auto& right = player.hands.input.right;
        auto& left = player.hands.input.left;
        hand.pose.position = {.27f, 1.07f, -.25f};
        player.Step(truck, "0 0 0 0");
        right.squeeze = 1;
        player.Step(truck, "0 0 0 0");
        hand.pose.position.x += .20f;
        player.Step(truck, "32767 0 0 0");
        const char* report = truck;
        switch (stop) {
        case Tracking: hand.tracked = false; player.tick += 1020; break;
        case Binding: right.squeeze_inactive = true; break;
        case Gap: player.tick += 1020; break;
        case Focus: player.hands.focused = false; break;
        case Panel: player.feed.Hold(true); player.feed.Hold(false); break;
        case Bike: report = motorcycle; break;
        case Foot: report = walking; break;
        case Map: player.feed.OnMenu(core::MenuStick::List); player.feed.OnMenu(core::MenuStick::Analog); break;
        case Exit: left.primary = true; break;
        case DuplicateRelease:
            right.squeeze = 0;
            player.tick -= 16;
            player.Step(R"({"ok": false, "stale": true})", "0 0 0 0");
            right.squeeze = 1;
            break;
        }
        player.Step(report, stop == Exit ? "0 0 0 0 16384 0 0" : "0 0 0 0");
        left.primary = false;
        hand.tracked = true;
        right.squeeze_inactive = false;
        player.hands.focused = true;
        hand.pose.position = {.27f, 1.07f, -.25f};
        player.Step(truck, "0 0 0 0");
        hand.pose.position.x -= .20f;
        player.Step(truck, "0 0 0 0");  // no recovery while still closed
    }
}

void TruckPickup() {
    for (auto action : {riding, coffin, unknown_ride, truck}) {
        Player player(action);
        auto& hand = player.hands.pose.right.grip.pose.position;
        hand = {.27f, action == truck ? 1.60f : 1.07f, -.25f};
        player.Step(action, "0 0 0 0");
        player.hands.input.right.squeeze = 1;
        player.Step(action, "0 0 0 0");
        hand.y = 1.07f;
        player.Step(action, "0 0 0 0");
        hand.x += .20f;
        player.Step(action, "0 0 0 0");
        if (player.feed.TakeTicks().right.ms) ++failures;
    }
}

void MotorcycleThrottle() {
    for (const auto ride : {motorcycle, truck, riding, coffin}) {
        Player player(ride);
        const bool bike = ride == motorcycle;
        auto& right = player.hands.input.right;
        auto& left = player.hands.input.left;
        auto& hand = player.hands.pose.right.grip;
        auto& q = hand.pose.orientation;
        player.Step(ride, "0 0 0 0");
        left.squeeze = right.squeeze = 1;
        player.Step(ride, "0 0 0 0");
        q = {0, std::sin(.30f), 0, std::cos(.30f)};
        player.Step(ride, "0 0 0 0");  // yaw about a different axis is not a throttle
        q = {std::sin(-.32f), 0, 0, std::cos(-.32f)};
        player.Step(ride, "0 0 0 0");  // rolling the other way stays at idle
        q = {std::sin(.32f), 0, 0, std::cos(.32f)};
        auto& other = player.hands.pose.left.grip.pose.orientation;
        other = q;
        player.Step(ride, "0 0 0 0");  // the whole handlebar pitches without turning the throttle
        q = {0, 0, 0, 1};
        other = {std::sin(-.32f), 0, 0, std::cos(-.32f)};
        player.Step(ride, "0 0 0 0");  // moving only the left grip cannot supply acceleration
        other = {0, 0, 0, 1};
        q = {std::sin(.32f), 0, 0, std::cos(.32f)};
        const auto full = bike ? "0 0 0 0 0 0 255" : "0 0 0 0";
        player.Step(ride, full);
        right.trigger = .4f;
        player.Step(ride, "0 0 0 0 0 0 102");
        right.trigger = 0;
        player.Step(ride, "0 0 0 0");  // a pedal has priority until a new grab
        right.squeeze = 0;
        q = {0, 0, 0, 1};
        player.Step(ride, "0 0 0 0");
        right.squeeze = 1;
        player.Step(ride, "0 0 0 0");
        q = {std::sin(.32f), 0, 0, std::cos(.32f)};
        player.Step(ride, full);
        hand.tracked = false;
        player.Step(ride, "0 0 0 0");
        hand.tracked = true;
        player.Step(ride, "0 0 0 0");
        q = {std::sin(.48f), 0, 0, std::cos(.48f)};
        player.Step(ride, "0 0 0 0");
        player.Step(walking, "0 0 0 0");
    }
}

void TruckPedalLossOnRepeatedTick() {
    Player player(truck);
    auto& right = player.hands.input.right;
    auto& grip = player.hands.pose.right.grip;
    right.trigger = .7f;
    player.Step(truck, "0 0 0 0 0 0 179");
    grip.tracked = false;
    player.tick -= 16;
    player.Step(R"({"ok": false, "stale": true})", "0 0 0 0");
    grip.tracked = true;
    player.Step(truck, "0 0 0 0");
    right.trigger = 0;
    player.Step(truck, "0 0 0 0");
    right.trigger = .7f;
    player.Step(truck, "0 0 0 0 0 0 179");
}

void TruckSteeringDoesNotRecede() {
    Player player(truck);
    player.depth = -.22f;
    player.Step(truck, "0 0 0 0");
    const auto pose = [&] {
        const auto first = player.head.find(' ', std::string("head sample 3 ").size());
        const auto second = first == std::string::npos ? first : player.head.find(' ', first + 1);
        return second == std::string::npos ? std::string{} : player.head.substr(second + 1);
    };
    const auto leaning = pose();
    player.hands.input.left.stick_x = .55f;
    for (int i = 0; i < 50; ++i) player.Step(truck, "21202 0 0 0");
    if (leaning.empty() || pose() != leaning) {
        std::fprintf(stderr, "truck: steering moved the fixed physical head from [%s] to [%s]\n", leaning.c_str(), pose().c_str());
        ++failures;
    }
    for (int i = 0; i < 50; ++i) player.Step(walking, "21202 0 0 0");
    if (pose() == leaning) {
        std::fprintf(stderr, "the walking stance must still return under a leaning head\n");
        ++failures;
    }
}

void TruckScannerUsesTheRightEar() {
    Player player(truck);
    player.Step(truck, "0 0 0 0");
    player.hands.input.right.trigger = .7f;
    player.Step(truck, "0 0 0 0 0 0 179");
    player.hands.pose.right.grip.pose.position = {.14f, 1.66f, .07f};
    player.Step(truck, "0 0 0 0 256 0 179");
    player.Step(truck, "0 0 0 0 256 0 179");
    player.Step(coffin, "0 0 0 0 0 0 179");
    player.Step(coffin, "0 0 0 0 0 0 179");
    player.hands.pose.right.grip.pose.position.z = -.4f;
    player.Step(coffin, "0 0 0 0 0 0 179");
    player.hands.pose.right.grip.pose.position.z = .07f;
    player.Step(coffin, "0 0 0 0 256 0 179");  // the board has the scanner too
}

// He could not use it on the board: six arrivals at the right ear in seconds 250 to 262 of his session of 2026-12-21, with the
// accelerator held at 1.00 in most of them, and no press.
void EveryRideScans() {
    for (const auto ride : {coffin, motorcycle, truck, riding, unknown_ride}) {
        for (const float pedal : {0.f, 1.f}) {
            Player player(ride);
            player.hands.input.right.trigger = pedal;
            const std::string rest = pedal ? "0 0 0 0 0 0 255" : "0 0 0 0", scans = pedal ? "0 0 0 0 256 0 255" : "0 0 0 0 256 0 0";
            player.Step(ride, rest.c_str());
            for (int arrival = 0; arrival < 2; ++arrival) {
                player.hands.pose.right.grip.pose.position = {.14f, 1.66f, .07f};
                player.Step(ride, scans.c_str());
                for (int i = 0; i < 9; ++i) player.Send(ride);
                player.Step(ride, rest.c_str());  // one short press, for as long as the hand stays
                player.hands.pose.right.grip.pose.position = {.20f, 1.35f, -.40f};
                player.Step(ride, rest.c_str());
            }
        }
    }
}

// The left hand at the left ear with Grip shows the game's markings, with the pedals as they are.
void EveryRideShowsTheMarkings() {
    constexpr auto silent = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false})";
    const auto expect = [](bool ok, const char* why) {
        if (ok) return;
        std::fprintf(stderr, "vehicle: %s\n", why);
        ++failures;
    };
    for (const auto ride : {coffin, motorcycle, truck, riding, unknown_ride}) {
        Player player(ride);
        const auto wait = [&](const char* report) { for (int i = 0; i < 25; ++i) player.Send(report); };
        const core::Vec3 ear{-.14f, 1.66f, .07f}, bar{-.20f, 1.35f, -.40f};
        auto& hand = player.hands.pose.left.grip.pose.position;
        player.hands.input.right.trigger = 1;
        wait(ride);
        hand = ear;
        wait(ride);
        expect(!player.feed.shows_interface(), "a hand that only rests at the ear shows nothing");
        player.hands.input.left.squeeze = 1;
        wait(ride);
        expect(player.feed.shows_interface(), "the accelerator does not refuse the Grip at the ear");
        player.hands.input.left.trigger = .5f;
        wait(ride);
        player.hands.input.right.trigger = player.hands.input.left.trigger = 0;
        wait(ride);
        player.hands.input.right.trigger = 1;
        wait(silent);
        expect(player.feed.shows_interface(), "nor do the brake, a pedal that changes and a report that is late");
        hand = bar;
        player.Send(ride);
        expect(!player.feed.shows_interface(), "and it goes with the hand back at the bar");
    }
}

void CrouchCannotEnterACab() {
    Player player(walking);
    player.Step(walking, "0 0 0 0");
    player.hands.input.right.stick_y = -1;
    player.Step(truck, "0 0 0 0");
    player.Step(truck, "0 0 0 0");
}

void ChangeWheeledVehicle() {
    Player player(truck);
    player.hands.input.left.squeeze = player.hands.input.right.squeeze = 1;
    player.Step(truck, "0 0 0 0");
    player.hands.pose.left.grip.pose.position.y += .12f;
    player.hands.pose.right.grip.pose.position.y -= .12f;
    player.Step(truck, "32767 0 0 0");
    player.Step(motorcycle, "0 0 0 0");  // an old wheel cannot steer the newly confirmed motorcycle
    player.Step(motorcycle, "0 0 0 0");
}

void ChangeVehicle() {
    Player player(riding);
    player.hands.input.left.squeeze = player.hands.input.right.squeeze = 1;
    player.Step(riding, "0 0 0 0");
    player.hands.pose.left.grip.pose.position.y += .12f;
    player.hands.pose.right.grip.pose.position.y -= .12f;
    player.Step(riding, "32767 0 0 0");
    player.Step(coffin, "0 0 0 0");
    player.Step(riding, "0 0 0 0");  // pick up a fresh wheel at this tilt
    player.Step(riding, "0 0 0 0");
    player.hands.pose.left.grip.pose.position.y -= .12f;
    player.hands.pose.right.grip.pose.position.y += .12f;
    player.Step(riding, "-32768 0 0 0");
}

// The right stick held down is the game's Fire in a truck and on a motorcycle, for as long as it is held, and nothing else there.
void FiresWhatItCarries() {
    static std::atomic<double> on = 1;
    core::Ideas::Hear([](const char*, double) { return &on; });
    for (const auto* ride : {truck, motorcycle}) {
        Player player(walking);
        auto& right = player.hands.input.right;
        right.stick_y = -1;
        player.Step(walking, "0 0 0 0 512 0 0");  // on foot it crouches
        player.Step(ride, "0 0 0 0");
        player.Step(ride, "0 0 0 0");  // and that push is no shot on board
        right.stick_y = 0;
        player.Step(ride, "0 0 0 0");
        right.stick_y = -1;
        for (int i = 0; i < 40; ++i) player.Step(ride, "0 0 0 0 512 0 0");
        right.trigger = .8f;
        player.Step(ride, "0 0 0 0 512 0 204");  // while he drives on
        right.trigger = 0;
        right.stick_x = .7f, right.stick_y = -.7f;
        player.Step(ride, "0 0 0 0");  // a turn that slips down
        right.stick_x = 0, right.stick_y = -1;
        player.hands.input.left.squeeze = right.squeeze = 1;
        player.Step(ride, "0 0 0 0 512 0 0");  // both hands on the wheel or the bar add no button
        right.stick_y = 0;
        player.Step(ride, "0 0 0 0");
        on = 0;
        right.stick_y = -1;
        player.Step(ride, "0 0 0 0");
        on = 1;
    }
    Player board(walking);
    board.Step(coffin, "0 0 0 0");
    board.Step(coffin, "0 0 0 0");
    board.hands.input.right.stick_y = -1;
    board.Step(coffin, "0 0 0 0");
    core::Ideas::Hear([](const char*, double) { return static_cast<const std::atomic<double>*>(nullptr); });
}

}  // namespace

int main() {
    FiresWhatItCarries();
    TruckLever();
    TruckLeverWaitsForTheHandle();
    TruckLeverKeepsTheOpenHandAcrossTheStick();
    TruckLeverSurvivesARepeatedSampleUnderTheStick();
    TruckLeverIsNotCaughtFromTheWheel();
    TruckLeverStaysUntilTheHandOpens();
    TruckLeverSurvivesATurn();
    TruckLeverSurvivesAButton();
    TruckLeverIsWideEnough();
    TruckCancel();
    TruckPickup();
    CoffinBoard();
    MissingRideAction();
    NoActionAfterSupport();
    BoardView();
    LeaveCoffinBoard();
    WheeledHandoff();
    LosePedalTracking();
    ChangeVehicle();
    ChangeWheeledVehicle();
    TruckPedalLossOnRepeatedTick();
    TruckSteeringDoesNotRecede();
    TruckScannerUsesTheRightEar();
    EveryRideScans();
    EveryRideShowsTheMarkings();
    CrouchCannotEnterACab();
    MotorcycleThrottle();
    Board(false);
    Board(true);
    LoseSupport(R"({"ok": true, "near": [false, false], "weapon": true, "aim": false, "vehicle": false, "bare": false})");
    LoseSupport(R"({"ok": false, "expired": true})");
    Leave(walking);
    Leave(walking, true);
    Leave(R"({"ok": true, "near": [false, false], "weapon": false, "aim": false})");
    Leave(R"({"ok": false, "stale": true})");
    Leave(R"({"ok": false, "expired": true})");
    return failures ? 1 : 0;
}
