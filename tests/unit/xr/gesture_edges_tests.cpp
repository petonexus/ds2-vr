// Transitions on the exact XR frame that would emit B. A repeated game tick can still have a new display time.
#include "xr/body_feed.h"

#include "fake_input.h"

#include <cstdio>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void Check(bool ok, const char* why) {
    if (!ok) {
        std::fprintf(stderr, "gesture edge: %s\n", why);
        ++failures;
    }
}

enum class Report { Ladder, Rope, RopeTransition, Bare, Busy, Cargo, HoldingBox, DifferentBox, DrawingFirearm, ReadyFirearm, Pistol, OtherGun, Support, MissingAction, Stale, Expired };

struct Player {
    Report report;
    xr::ControllerFrame controls{};
    std::uint64_t tick = 100, display = 1000, pad_tick = 0, arm_tick = 0;
    bool down = false, swing = false, drawing = false;
    float yaw = 0;  // where the head looks, in radians
    int draws = 0, left_y = 0, climb_pulses = 0, descend_pulses = 0, right_trigger = 0;
    // A blow with the held box takes the player out of the basic action, and the box is then no longer one to strike with.
    std::optional<std::uint64_t> begins_after = 20, asked;
    std::optional<bool> enemy;
    static constexpr std::uint64_t kBlowMs = 160;
    bool Blow() const { return begins_after && asked && tick >= *asked + *begins_after && tick < *asked + *begins_after + kBlowMs; }
    std::vector<std::uint64_t> presses;
    xr::BodyFeed feed{[this](const std::string& request) { return Reply(request); }};

    explicit Player(Report initial) : report(initial) {
        controls.focused = true;
        controls.input.left = controls.input.right = {.active = true};
        controls.pose.left.grip = {true, true, {{}, {-.24f, 1.02f, -.10f}}};
        controls.pose.right.grip = {true, true, {{}, {.1f, 1.5f, -.42f}}};
        std::string why;
        Check(feed.Begin(tick, 60000, why), "begin");
    }

    std::string Reply(const std::string& request) {
        if (request.find(" begin ") != std::string::npos) return R"({"ok": true, "id": 3})";
        if (request == core::FistRequest() && enemy) return core::FistReply({.reachable = enemy});
        if (request.starts_with("pad xr sample")) {
            if (pad_tick == tick) return R"({"ok": false, "stale": true})";
            pad_tick = tick;
            std::istringstream words(request);
            std::string word;
            int buttons = 0;
            right_trigger = 0;
            for (int i = 1; words >> word; ++i) {
                if (i == 7) {
                    const int y = std::stoi(word);
                    if (y == 32767 && left_y != 32767) ++climb_pulses;
                    if (y <= -32767 && left_y > -32767) ++descend_pulses;
                    left_y = y;
                }
                if (i == 10) buttons = std::stoi(word);
                if (i == 12) right_trigger = std::stoi(word);
            }
            const bool draw = (buttons & core::kPadRight) != 0;
            if (draw && !drawing) ++draws;
            drawing = draw;
            const bool b = (buttons & core::kPadB) != 0;
            if (b && !down) presses.push_back(display);
            if (b && !down && report == Report::HoldingBox) asked = tick;
            down = b;
        }
        if (request.starts_with("arms sample")) {
            if (arm_tick == tick) return R"({"ok": false, "stale": true})";
            arm_tick = tick;
            swing |= request.find(" swing ") != std::string::npos;
            switch (report) {
            case Report::Ladder:
                return R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false, "ladder": true, "bare": false})";
            case Report::Rope:
                return R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false, "rope": true, "rope_vertical": true, "rope_spot": [1,10,20,30,0,1]})";
            case Report::RopeTransition:
                return R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false, "rope": true})";
            case Report::Bare:
                return R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false, "bare": true})";
            case Report::Busy:
                return R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false, "bare": false})";
            case Report::Cargo:
                return R"({"ok": true, "near": [false, true], "weapon": false, "aim": false, "vehicle": false, "bare": false})";
            case Report::HoldingBox:
                if (Blow()) return R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false, "hands": ["free", "cargo"], "held_piece": [null, null]})";
                return R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false, "hands": ["free", "cargo"], "held_piece": [null, "18446744073709551550"]})";
            case Report::DifferentBox:
                return R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false, "hands": ["free", "cargo"], "held_piece": [null, "18446744073709551551"]})";
            case Report::MissingAction:
                return R"({"ok": true, "near": [false, false], "weapon": false, "aim": false})";
            case Report::DrawingFirearm:
                return R"({"ok": true, "near": [false, false], "weapon": true, "aim": false, "vehicle": false, "firearm_unready": 43, "bare": false})";
            case Report::ReadyFirearm:
                return R"({"ok": true, "near": [false, false], "weapon": true, "aim": true, "vehicle": false, "firearm": 43, "sight": true, "bare": false})";
            case Report::Pistol:
                return R"({"ok": true, "near": [false, false], "weapon": true, "aim": false, "vehicle": false, "magazine": 43, "bare": false})";
            case Report::OtherGun:
                return R"({"ok": true, "near": [false, false], "weapon": true, "aim": false, "vehicle": false, "magazine": 44, "bare": false})";
            case Report::Support:
                return R"({"ok": true, "near": [false, false], "weapon": true, "aim": true, "vehicle": false, "bare": false})";
            case Report::Stale:
                return R"({"ok": false, "stale": true})";
            case Report::Expired:
                return R"({"ok": false, "expired": true})";
            }
        }
        return R"({"ok": true})";
    }

    void Step(bool duplicate_tick = false, bool duplicate_pose = false) {
        if (!duplicate_tick) tick += 20;
        if (!duplicate_pose) display += 20;
        xr::StereoFrame frame{nullptr, {{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}}, static_cast<XrTime>(display * 1'000'000)};
        for (std::size_t i = 0; i < 2; ++i)
            frame.views[i].pose = {{0, std::sin(yaw / 2), 0, std::cos(yaw / 2)}, {i ? .03f : -.03f, 1.7f, 0}};
        frame.view_flags = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT |
                           XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_POSITION_TRACKED_BIT;
        frame.view_tick = tick;
        frame.view_serial = display;
        feed.Send(frame, controls);
    }

    void Lift() {
        controls.input.left.trigger = 1;
        for (int i = 0; i < 16; ++i) Step();
        controls.input.left.squeeze = 1;
        for (int i = 0; i < 6; ++i) Step();
        for (int i = 1; i <= 14; ++i) {
            const float t = i / 14.f;
            controls.pose.left.grip.pose.position = {-.24f + .28f * t, 1.02f + .32f * t, -.10f - .32f * t};
            Step();
        }
        Check(presses.empty(), "no reload before release");
    }

    void Release(Report latest, bool repeated = false) {
        controls.input.left.squeeze = 0;
        if (repeated) Step(true);  // new predicted pose, previous game tick; both leases reject this sample
        report = latest;
        for (int i = 0; i < 8; ++i) Step();
    }

    void Open() {
        controls.input.right.squeeze = 0;
        controls.pose.right.grip.pose.position = {.22f, 1.42f, -.16f};
        Step();
    }

    void Strike(Report final_report) {
        controls.input.right.squeeze = 1;
        for (int i = 0; i < 6; ++i) Step();
        for (int i = 1; i <= 6; ++i) {
            if (i == 6) report = final_report;
            controls.pose.right.grip.pose.position.z = -.16f - .05f * i;
            Step();
        }
    }
};

void CargoRelease() {
    const std::string side = "/user/hand/right";
    for (const std::string action : {"squeeze", "trigger"}) {
        for (const bool lost : {false, true}) {
            fake::Reset();
            xr::ActionProfile profile;
            xr::ActionSession state;
            Check(xr::CreateActionProfile(fake::Api(), fake::HandleFrom<XrInstance>(1), &profile) == xr::ActionStatus::Ready, "profile");
            Check(xr::AttachActions(fake::Api(), fake::HandleFrom<XrSession>(2), profile, &state) == xr::SyncStatus::Attached, "attach");
            Player player(Report::Cargo);
            if (action == "trigger") fake::world.unbound.insert({"squeeze", side});  // simple controller
            fake::world.floats[{action, side}] = 1;
            for (int i = 0; i < 9; ++i) {
                if (i == 6) {
                    if (lost) fake::world.unbound.insert({action, side});
                    else fake::world.floats[{action, side}] = 0;
                }
                Check(xr::SyncInput(fake::Api(), profile, &state) == xr::SyncStatus::SyncComplete, "sync");
                player.controls.input = state.input;
                player.controls.pose.right.grip.pose.position.z = -.20f - .06f * i;
                player.Step();
            }
            Check(player.swing == !lost, "only a real grip or trigger release throws cargo");
        }
    }
}

void LostReloadGrip() {
    fake::Reset();
    xr::ActionProfile profile;
    xr::ActionSession state;
    Check(xr::CreateActionProfile(fake::Api(), fake::HandleFrom<XrInstance>(1), &profile) == xr::ActionStatus::Ready, "profile");
    Check(xr::AttachActions(fake::Api(), fake::HandleFrom<XrSession>(2), profile, &state) == xr::SyncStatus::Attached, "attach");
    Player player(Report::Pistol);
    const auto hip = player.controls.pose.left.grip.pose.position;
    const fake::Key grip{"squeeze", "/user/hand/left"};
    fake::world.floats[{"trigger", grip.second}] = 1;
    const auto sample = [&] {
        Check(xr::SyncInput(fake::Api(), profile, &state) == xr::SyncStatus::SyncComplete, "sync");
        player.controls.input = state.input;
        player.Step();
    };
    player.Lift();
    fake::world.floats[grip] = .38f;  // eased, but still holding the magazine
    sample();
    fake::world.unbound.insert(grip);
    sample();
    sample();
    Check(player.presses.empty(), "losing the grip below the gun cannot release the magazine");

    player.controls.pose.left.grip.pose.position = hip;
    fake::world.unbound.clear();
    fake::world.floats[grip] = 1;
    sample();
    player.Lift();
    player.Release(Report::Pistol);
    Check(player.presses.empty(), "an inactive grip cannot prime another lift on returning closed");

    player.controls.pose.left.grip.pose.position = hip;
    player.Lift();
    fake::world.floats[grip] = 0;
    sample();
    fake::world.unbound.insert(grip);
    sample();
    Check(player.presses.size() == 1 && player.down, "a fresh lift and real opening keep their full press");
}

void ReleaseFrame() {
    for (const bool repeated : {false, true}) {
        Player same(Report::Pistol);
        same.Lift();
        same.Release(Report::Pistol, repeated);
        Check(same.presses.size() == 1 && !same.down, "one reload even if the first release tick repeats");
        for (const auto next : {Report::OtherGun, Report::Support, Report::Bare, Report::Expired}) {
            Player changed(Report::Pistol);
            changed.Lift();
            changed.Release(next, repeated);
            if (!changed.presses.empty())
                std::fprintf(stderr, "release report=%d duplicate=%d\n", static_cast<int>(next), static_cast<int>(repeated));
            Check(changed.presses.empty(), "new equipment, support or expired arms on the delivery frame vetoes B");
        }
    }
    Player stale_pose(Report::Pistol);
    stale_pose.Lift();
    stale_pose.Step(false, true);
    stale_pose.Release(Report::Pistol);
    Check(stale_pose.presses.empty(), "a duplicate pose cancels the lift even if the game tick advances");
}

void LostPunchGrip() {
    for (const auto side : xr::kHands) {
        Player player(Report::Bare);
        for (int i = 0; i < 8; ++i) player.Open();
        player.controls.input.right.squeeze = 1;
        for (int i = 0; i < 6; ++i) player.Step();
        auto& lost = player.controls.input[side];
        lost.squeeze_inactive = true;
        lost.squeeze = 0;
        player.Step();
        player.Step();
        Check(player.presses.empty(), "a lost grip binding is not a punch by itself");
        lost.squeeze_inactive = false;
        player.Strike(Report::Bare);  // right grip still closed when both bindings return: it is a fist, and it strikes
        Check(player.presses.size() == 1, "a closed fist that goes out after a lost binding strikes once");
        for (int i = 0; i < 30; ++i) player.Open();
        player.Strike(Report::Bare);
        Check(player.presses.size() == 2, "and again after the cooldown");
    }
}

void StrikeFrame() {
    for (const auto next : {Report::Cargo, Report::Busy, Report::Pistol, Report::Expired}) {
        Player player(Report::Bare);
        for (int i = 0; i < 8; ++i) player.Open();
        player.Strike(next);
        if (!player.presses.empty()) std::fprintf(stderr, "strike report=%d\n", static_cast<int>(next));
        Check(player.presses.empty(), "never start melee on the frame that reports cargo, occupied hands, a gun or lost arms");
    }
}

void Cooldown() {
    for (int interruption = 0; interruption < 4; ++interruption) {
        Player player(Report::Bare);
        for (int i = 0; i < 8; ++i) player.Open();
        player.Strike(Report::Bare);
        Check(player.presses.size() == 1, "the first punch is valid");
        // The action can leave on-foot state during a real punch. The 500 ms cooldown must survive that change.
        if (interruption == 1) player.report = Report::Busy;
        if (interruption == 2) player.controls.pose.left.grip.tracked = false;
        if (interruption == 3) player.feed.Hold(true);
        player.Step();
        player.Step();
        player.report = Report::Bare;
        player.controls.pose.left.grip.tracked = true;
        player.feed.Hold(false);
        for (int i = 0; i < 4; ++i) player.Open();
        player.Strike(Report::Bare);
        if (player.presses.size() > 1)
            std::fprintf(stderr, "interrupt=%d, second edge after %llu ms\n", interruption,
                         static_cast<unsigned long long>(player.presses[1] - player.presses[0]));
        Check(player.presses.size() == 1, "context cancellation must not erase the punch cooldown");
    }
}

// Keep the existing recall command exclusive to a deliberate draw with free hands.
void Ladder() {
    for (int change = 0; change < 19; ++change) {
        Player p(change == 2 ? Report::Bare : Report::Ladder);
        const bool left = change != 1;
        auto& hand = left ? p.controls.pose.left.grip : p.controls.pose.right.grip;
        auto& input = left ? p.controls.input.left : p.controls.input.right;
        auto& pos = hand.pose.position;
        pos = {left ? -.18f : .18f, change == 3 ? 1.18f : 1.78f, change == 4 ? .12f : -.39f};
        if (change == 5) input.squeeze = 1;
        for (int i=0; i<12; ++i) p.Step();
        input.squeeze = 1;
        for (int i=0; i<3; ++i) p.Step();
        for (int i=0; i<14; ++i) {
            pos.y -= change == 6 ? .005f : .023f;
            if (i == 5) {
                if (change == 7) hand.tracked = false;
                if (change == 8) p.controls.focused = false;
                if (change == 9) input.squeeze_inactive = true;
                if (change == 10) p.report = Report::Busy;
                if (change == 11) p.controls.input.left.stick_y = -.67f;
                if (change == 12) p.feed.Hold(true);
                if (change == 13) input.trigger = .5f;
                if (change == 14) pos.x += .3f;
                if (change == 15) { p.controls.focused = false; p.Step(true); p.controls.focused = true; }
                if (change == 16) { hand.tracked = false; p.Step(true); hand.tracked = true; }
                if (change == 17) p.display += 96;
                if (change == 18) { input.squeeze = 0; p.Step(true); input.squeeze = 1; }
            }
            p.Step();
            if (change == 11 && i == 5) Check(p.left_y < -12000, "the physical stick takes precedence");
            if (i == 6) {
                hand.tracked = true;
                p.controls.focused = true;
                input.squeeze_inactive = false;
                if (change == 10) p.report = Report::Ladder;
                p.controls.input.left.stick_y = input.trigger = 0;
                p.feed.Hold(false);
            }
        }
        if (change < 2) {
            Check(p.climb_pulses == 1 && p.left_y == 32767, "either hand requests a short native upward ladder step");
            p.report = Report::Busy;
            p.Step();
            Check(p.left_y == 0, "leaving the ladder stops the stick on that very sample");
            p.report = Report::Ladder;
        }
        for (int i=0; i<22; ++i) p.Step();
        if (p.climb_pulses != (change < 2)) std::fprintf(stderr, "climb context %d, %d pulses\n", change, p.climb_pulses);
        Check(p.climb_pulses == (change < 2) && p.left_y == 0 && p.presses.empty() && !p.draws,
              "only one fresh tracked pull on a ladder can climb, without dismounting or drawing");
    }
}

void AlternateLadderHands() {
    enum Handoff { BeforeCatch, Early, During, After, Duplicate, DuplicateEnd, LostTracking, Manual };
    for (const auto first : xr::kHands) {
        for (const auto change : {BeforeCatch, Early, During, After, Duplicate, DuplicateEnd, LostTracking, Manual}) {
            Player p(Report::Ladder);
            const auto second = first == xr::Hand::Left ? xr::Hand::Right : xr::Hand::Left;
            auto& a = p.controls.pose[first].grip;
            auto& b = p.controls.pose[second].grip;
            auto& old = p.controls.input[first].squeeze;
            auto& next = p.controls.input[second].squeeze;
            const float x = first == xr::Hand::Left ? -.18f : .18f;
            a.pose.position = {x, 1.78f, -.39f};
            b.pose.position = {-x, 1.78f, -.39f};
            for (int i = 0; i < 12; ++i) p.Step();
            old = 1;
            p.Step();
            for (int i = 0; i < 9; ++i) {
                a.pose.position.y -= .023f;
                p.Step();
            }
            Check(p.climb_pulses == 1, "the first hand pulls");
            if (change == BeforeCatch) {
                old = 0;
                p.Step();
            }
            next = 1;
            p.Step();
            if (change == Early) old = 0;
            for (int i = 0; i < 15; ++i) {
                b.pose.position.y -= change == DuplicateEnd ? .034f : .023f;
                if (change == DuplicateEnd && i == 7) p.Step(true);
                if (i == 4) {
                    if (change == During) old = 0;
                    if (change == Duplicate) {
                        old = 0;
                        p.Step(true);
                    }
                    if (change == LostTracking) a.tracked = false;
                    if (change == Manual) p.controls.input.left.stick_y = -.8f;
                }
                p.Step();
                if (change == After && p.climb_pulses == 2) old = 0;
                a.tracked = true;
                p.controls.input.left.stick_y = 0;
            }
            for (int i = 0; i < 22; ++i) p.Step();
            const auto expected = (change == LostTracking || change == Manual) ? 1 : 2;
            if (p.climb_pulses != expected)
                std::fprintf(stderr, "first=%d handoff=%d pulses=%d\n", static_cast<int>(first), change, p.climb_pulses);
            Check(p.climb_pulses == expected && p.left_y == 0 && p.presses.empty() && !p.draws,
                  "one step per valid pull and no step on interruption");
        }
    }
}

void BoundedLadderAscent() {
    for (const bool open : {false, true}) {
        Player p(Report::Ladder);
        auto& position = p.controls.pose.right.grip.pose.position;
        auto& squeeze = p.controls.input.right.squeeze;
        position = {.18f, 1.78f, -.39f};
        for (int i = 0; i < 10; ++i) p.Step();
        squeeze = 1;
        p.Step();
        for (int i = 0; i < 10; ++i) {
            position.y -= .023f;
            p.Step();
        }
        Check(p.left_y == 32767, "an upward pull starts at the upper catch");
        if (open) squeeze = 0;
        for (int i = 0; i < 10; ++i) {
            p.Step();
            Check(p.left_y == (open ? 0 : 32767), "climb through the start animation only while the grip stays closed");
        }
        for (int i = 0; i < 5; ++i) p.Step();
        Check(p.left_y == 0 && p.climb_pulses == 1, "the ascent finishes without auto-repeat");
    }
}

void DescendLadder() {
    for (const auto side : xr::kHands) {
        for (const bool released : {false, true}) {
            Player p(Report::Ladder);
            auto& position = p.controls.pose[side].grip.pose.position;
            auto& squeeze = p.controls.input[side].squeeze;
            position = {side == xr::Hand::Left ? -.18f : .18f, 1.45f, -.39f};
            for (int i = 0; i < 10; ++i) p.Step();
            squeeze = 1;
            p.Step();
            for (int i = 0; i < 15; ++i) {
                position.y += .023f;
                if (released && i == 4) squeeze = 0;
                p.Step();
            }
            Check(p.descend_pulses == !released && !p.climb_pulses, "a closed low grip pulls upward to descend");
            for (int i = 0; i < 5; ++i) p.Step();
            Check(p.left_y == (released ? 0 : -32768), "keep a tracked descent through the ladder start animation");
            for (int i = 0; i < 7; ++i) p.Step();
            Check(p.descend_pulses == !released && p.left_y == 0, "a held low grip returns to rest without repeating");
        }
    }
}

void RecaptureDuringLadderPull() {
    for (const auto side : xr::kHands) {
        Player p(Report::Ladder);
        auto& pulling = p.controls.pose[side].grip.pose.position;
        const auto other = side == xr::Hand::Left ? xr::Hand::Right : xr::Hand::Left;
        pulling = {side == xr::Hand::Left ? -.18f : .18f, 1.78f, -.39f};
        p.controls.pose[other].grip.pose.position = {-pulling.x, 1.78f, -.39f};
        for (int i = 0; i < 9; ++i) p.Step();
        p.controls.input[side].squeeze = 1;
        p.Step();
        for (int i = 0; i < 14; ++i) {
            if (i == 5) p.controls.input[other].squeeze = 1;
            pulling.y -= .023f;
            p.Step();
        }
        Check(p.climb_pulses == 1, "an early grip on the other rung leaves the first valid pull intact");
    }
}

void LookAsideOnRope() {
    for (const float aside : {0.f, 1.05f}) {
        Player p(Report::Rope);
        auto& position = p.controls.pose.right.grip.pose.position;
        position = {.18f, 1.45f, -.39f};
        for (int i = 0; i < 10; ++i) p.Step();
        p.controls.input.right.squeeze = 1;
        p.Step();
        for (int i = 0; i < 10; ++i) {
            p.yaw = i == 2 || i == 3 ? aside : 0;
            position.y += .023f;
            p.Step();
        }
        Check(p.descend_pulses == 1, "a look aside does not end the way down");
    }
}

void DescendRope() {
    for (const auto scene : {Report::Rope, Report::RopeTransition}) {
        Player p(scene);
        auto& position = p.controls.pose.right.grip.pose.position;
        position = {.18f, 1.45f, -.39f};
        for (int i = 0; i < 10; ++i) p.Step();
        p.controls.input.right.squeeze = 1;
        p.Step();
        for (int i = 0; i < 10; ++i) {
            position.y += .023f;
            p.Step();
        }
        if (scene == Report::Rope) {
            Check(p.descend_pulses == 1 && p.left_y == -32767, "a lower pull descends on a confirmed vertical rope");
            p.report = Report::RopeTransition;
            p.Step();
            Check(!p.left_y && p.presses.empty(), "leaving a vertical rope mode stops the same input sample");
        } else Check(!p.left_y && !p.descend_pulses, "rope entry, slope or handover cannot drive a descent");
        p.controls.pose.left.grip.tracked = false;
        p.Step();
        Check(!p.left_y && p.presses.empty(), "losing an anchor brakes without requesting an action");
    }
}

void CargoStrikeOrThrow() {
    enum Case { Hold, LateOpen, Open, Replace, Nearby, Lost };
    for (const auto input : {Hold, LateOpen, Open, Replace, Nearby, Lost}) {
        Player p(input == Nearby ? Report::Cargo : Report::HoldingBox);
        p.enemy = true;  // in reach: with nobody known there the swing keeps its throw
        auto& grip = p.controls.input.right.squeeze;
        auto& pose = p.controls.pose.right.grip;
        grip = 1;
        pose.pose.position = {.22f, 1.42f, -.16f};
        for (int i = 0; i < 9; ++i) p.Step();
        for (int i = 1; i <= 6; ++i) {
            pose.pose.position.z = -.16f - i * .05f;
            p.Step();
        }
        if (input == Open) {
            grip = 0;
            pose.pose.position.z -= .05f;
        }
        if (input == Replace) p.report = Report::DifferentBox;
        if (input == Lost) pose.tracked = false;
        for (int i = 0; i < 10; ++i) p.Step();
        const bool strike = input == Hold || input == LateOpen;
        Check(p.presses.size() == (strike ? 1u : 0u), "only the same tracked and still held crate can request a strike");
        if (input == LateOpen) {
            grip = .55f;
            for (int i = 0; i < 4; ++i) {
                pose.pose.position.z -= .05f;
                p.Step();
            }
            grip = 0;
            pose.pose.position.z -= .05f;
            p.Step();
            Check(!p.swing && p.presses.size() == 1, "loosening a committed strike's grip cannot rearm its throw");
            grip = 1;
            for (int i = 0; i < 4; ++i) {
                pose.pose.position.y += .035f;
                p.Step();
            }
            grip = 0;
            pose.pose.position.y += .035f;
            p.Step();
            Check(p.swing && p.presses.size() == 1, "a new grip after a full opening can throw normally");
        } else if (input == Hold) {
            grip = 0;
            p.Step();
            Check(!p.swing && p.presses.size() == 1, "the same strike cannot also throw the crate");
        } else if (input == Open) Check(p.swing, "opening in motion cancels the strike and leaves the throw");
    }
}

// The hand opens on its way out with the strike already asked for. Only a blow that the game has begun takes the throw.
void ThrowBeforeTheBlow() {
    for (const bool begun : {false, true}) for (const int wait : {1, 2, 3}) {
        Player p(Report::HoldingBox);
        p.enemy = true;  // so that the strike is asked for while the hand still travels
        p.begins_after = begun ? std::optional<std::uint64_t>(0) : std::nullopt;
        auto& pose = p.controls.pose.right.grip.pose.position;
        p.controls.input.right.squeeze = 1;
        pose = {.22f, 1.42f, -.16f};
        for (int i = 0; i < 9; ++i) p.Step();
        for (int i = 0; i < 20 && p.presses.empty(); ++i) {
            pose.z -= .05f;
            p.Step();
        }
        Check(p.presses.size() == 1, "an enemy in reach is struck at without a stop");
        for (int i = 0; i < wait; ++i) {
            pose.z -= .05f;
            p.Step();
        }
        p.controls.input.right.squeeze = 0;
        pose.z -= .05f;
        p.Step();
        Check(p.swing == !begun, begun ? "a blow under way keeps the crate" : "a hand that opens before the game's blow throws");
        Check(!p.down, "and the strike is asked for no longer");
    }
    // The game never took that strike. The case is carried on in the same grip and thrown later.
    Player later(Report::HoldingBox);
    later.enemy = true;
    later.begins_after.reset();
    auto& pose = later.controls.pose.right.grip.pose.position;
    later.controls.input.right.squeeze = 1;
    pose = {.22f, 1.42f, -.16f};
    for (int i = 0; i < 9; ++i) later.Step();
    for (int i = 0; i < 20 && later.presses.empty(); ++i) {
        pose.z -= .05f;
        later.Step();
    }
    later.enemy = false;
    for (int i = 0; i < 60; ++i) later.Step();
    for (int i = 0; i < 6; ++i) {
        pose.y += .05f;
        later.Step();
    }
    later.controls.input.right.squeeze = 0;
    pose.y += .05f;
    later.Step();
    Check(later.presses.size() == 1 && later.swing, "a strike that never came does not spoil the next throw");
}

void HipDraw() {
    for (int change = 0; change < 17; ++change) {
        Player p(Report::Bare);
        auto& r = p.controls.input.right;
        auto& hand = p.controls.pose.right.grip;
        auto& pos = hand.pose.position;
        pos = {.27f, 1.02f, -.045f};
        if (change == 1) pos.y = 1.39f;  // a guard in front of the chest
        if (change == 2) pos.x = -.24f;
        if (change == 3) r.squeeze = 1;
        if (change == 15) r.trigger = .8f;
        for (int i = 0; i < 8; ++i) p.Step();
        r.squeeze = 1;
        if (change == 16) r.trigger = .8f;
        for (int i = 0; i < 4; ++i) p.Step();
        for (int i = 0; i < 12; ++i) {
            pos.y += change == 4 ? .005f : .022f;
            if (change != 5) pos.z -= .017f;
            if (i == 3) {
                if (change == 6) r.trigger = .4f;
                if (change == 7) p.controls.input.left.squeeze = 1;
                if (change == 8) p.feed.Hold(true);
                if (change == 9) hand.tracked = false;
                if (change == 10) p.report = Report::Cargo;
                if (change == 11) p.report = Report::Pistol;
                if (change == 12) r.squeeze_inactive = true;
                if (change == 13) p.controls.focused = false;
                if (change == 14) p.report = Report::Busy;
            }
            p.Step();
            if (i == 4) {
                p.report = Report::Bare;
                p.controls.focused = true;
                r.trigger = 0;
                r.squeeze_inactive = false;
                p.controls.input.left.squeeze = 0;
                hand.tracked = true;
                p.feed.Hold(false);
            }
        }
        for (int i = 0; i < 20; ++i) p.Step();
        if (p.draws != (change == 0)) std::fprintf(stderr, "hip scenario %d: %d draws\n", change, p.draws);
        Check(p.draws == (change == 0) && !p.drawing, "only a fresh upward and forward draw recalls the weapon once");
        if (!change) Check(p.presses.empty(), "drawing never punches or reloads");
    }
}

void TriggerDuringDraw() {
    for (const bool tracked : {false, true}) {
        Player p(Report::Bare);
        auto& grip = p.controls.pose.right.grip;
        auto& input = p.controls.input.right;
        grip.pose.position = {.27f, 1.02f, -.045f};
        for (int i = 0; i < 8; ++i) p.Step();
        input.squeeze = 1;
        p.Step();
        for (int i = 0; i < 12 && !p.draws; ++i) {
            grip.pose.position.y += .022f;
            grip.pose.position.z -= .017f;
            p.Step();
        }
        Check(p.draws == 1 && !p.right_trigger, "the hip gesture sends one recall with a neutral trigger");

        p.report = Report::DrawingFirearm;
        grip.tracked = tracked;
        input.trigger = .8f;
        p.Step();
        Check(!p.right_trigger, "an early trigger during the native draw never reaches the game");
        p.report = Report::Stale;
        p.Step();
        Check(!p.right_trigger, "a stale arm report cannot pass an interrupted pull");
        p.report = Report::MissingAction;
        p.Step();
        Check(!p.right_trigger, "an absent action cannot confirm holstering and discharge a blocked pull");
        grip.tracked = true;
        p.report = Report::ReadyFirearm;
        p.Step();
        Check(!p.right_trigger, "the same pull cannot carry into the ready firearm");
        input.trigger = 0;
        p.Step();
        input.trigger = .8f;
        p.Step();
        Check(p.right_trigger == 204 && p.draws == 1, "only a fresh pull sends the original pressure");
    }
    Player equipment(Report::Support);  // weapon out, but no claimed firearm
    equipment.controls.input.right.trigger = .8f;
    equipment.Step();
    Check(equipment.right_trigger == 204, "unclassified equipment keeps its native trigger");
}

}  // namespace

int main() {
    Ladder();
    AlternateLadderHands();
    BoundedLadderAscent();
    DescendLadder();
    LookAsideOnRope();
    DescendRope();
    RecaptureDuringLadderPull();
    CargoStrikeOrThrow();
    ThrowBeforeTheBlow();
    HipDraw();
    TriggerDuringDraw();
    CargoRelease();
    LostReloadGrip();
    ReleaseFrame();
    LostPunchGrip();
    StrikeFrame();
    Cooldown();
    return failures ? 1 : 0;
}
