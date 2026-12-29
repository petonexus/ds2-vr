// Hand over hand on a ladder, through what the controllers send, where the mod is told to draw the hands, and what the game's
// pad gets.
#include "xr/body_feed.h"

#include "fake_input.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

namespace {

int failures = 0;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ladder hold: %s\n", why);
    ++failures;
}

constexpr float kEyes = 1.7f, kStep = .28f, kWidth = .44f;
constexpr float kNarrow = .233f;  // the ladder that he carries, S036/013
const core::Quat kThumbUp{.70710678f, 0, 0, .70710678f};
// A fist across a rung has its thumb inward.
constexpr std::array kThumbIn{core::Quat{0, -.70710678f, 0, .70710678f}, core::Quat{0, .70710678f, 0, .70710678f}};

struct Hold {
    bool rail = false;
    float along = 0, aside = 0;
};

struct Player {
    xr::ControllerFrame controls{};
    std::uint64_t tick = 100, display = 1000;
    unsigned frame_ms = 11;
    bool ladder = true, placed = true;
    bool rock = false;      // at the end of the ladder, so the game says no to a stick that goes up there
    bool edge = false;      // the game offers to climb onto something, at the height where the hands close
    unsigned bars = 0, both = 0;  // hands said to be on an edge, and samples that say a ladder too: the mod refuses those whole
    float body = 5, left = 0;  // metres above the foot of the ladder, and still to go of a step
    float top = 9;             // to the end of the ladder
    float width = kWidth, ahead = .5f, eyes = kEyes;
    int way = 0, up_steps = 0, down_steps = 0;
    unsigned pushed = 0;
    int left_x = 0, left_y = 0, buttons = 0, triggers = 0;
    std::array<std::optional<Hold>, 2> drawn{};
    std::uint64_t pad_tick = 0, arm_tick = 0;
    xr::BodyFeed feed{[this](const std::string& request) { return Reply(request); }};

    Player() {
        controls.focused = true;
        controls.input.left = controls.input.right = {.active = true};
        controls.pose.left.grip = {true, true, {{}, {-.12f, 1.5f, -.42f}}};
        controls.pose.right.grip = {true, true, {{}, {.12f, 1.5f, -.42f}}};
        std::string why;
        Check(feed.Begin(tick, 600'000, why), "begin");
        Wait(220);
        feed.TakeTicks();
    }

    // The game climbs in whole steps, after a moment of the stick, and one that began goes on to its end.
    void Climb() {
        const int stick = left_y > 5500 ? 1 : left_y < -5500 ? -1 : 0;
        if (left <= 0) {
            pushed = stick ? pushed + frame_ms : 0;
            if (stick && pushed >= 90) {
                left = kStep;
                way = stick;
                ++(stick > 0 ? up_steps : down_steps);
            }
        }
        if (left <= 0) return;
        const float moved = std::min(left, .95f * static_cast<float>(frame_ms) / 1000);
        left -= moved;
        body += moved * static_cast<float>(way);
        if (left < 1e-5f) {
            left = 0;
            pushed = stick == way ? 90 : 0;
        }
    }

    void ReadHolds(const std::string& request) {
        drawn = {};
        const auto at = request.find(" ladder ");
        if (at == std::string::npos) return;
        std::istringstream words(request.substr(at + 8));
        for (auto& hand : drawn) {
            std::string kind;
            words >> kind;
            if (kind == "lost") continue;
            Hold hold{kind == "rail"};
            int thumb = 0;
            Check((hold.rail || kind == "rung") && static_cast<bool>(words >> hold.along >> hold.aside >> thumb) && std::abs(thumb) == 1,
                  "a hold is said whole");
            hand = hold;
        }
    }

    std::string Reply(const std::string& request) {
        if (request.find(" begin ") != std::string::npos) return R"({"ok": true, "id": 3})";
        if (request.starts_with("pad xr sample")) {
            if (pad_tick == tick) return R"({"ok": false, "stale": true})";
            pad_tick = tick;
            std::istringstream words(request);
            std::string word;
            buttons = triggers = 0;  // left out of the request at rest
            for (int i = 1; words >> word; ++i) {
                if (i == 6) left_x = std::stoi(word);
                if (i == 7) left_y = std::stoi(word);
                if (i == 10) buttons = std::stoi(word);
                if (i > 10) triggers += std::stoi(word);
            }
            if (ladder) Climb();
        }
        if (request.starts_with("arms sample")) {
            if (arm_tick == tick) return R"({"ok": false, "stale": true})";
            arm_tick = tick;
            ReadHolds(request);
            const auto at = request.find(" bars ");
            bars = at == std::string::npos ? 0 : static_cast<unsigned>(request[at + 6] - '0');
            both += bars && (drawn[0] || drawn[1]);
            std::string reply = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false)";
            if (ladder) reply += R"(, "ladder": true)";
            if (ladder && rock && left_y > 5500) reply += R"(, "ladder_refused": true)";
            if (ladder && placed) {
                char spot[200];
                std::snprintf(spot, sizeof spot, R"(, "ladder_spot": [0,%.4f,%.4f,1,0,0,0,1,0,%.4f,0.03,%.4f,%.4f])",
                              static_cast<double>(-kEyes - body), static_cast<double>(-ahead), static_cast<double>(width), static_cast<double>(top), static_cast<double>(body));
                reply += spot;
            }
            if (edge) reply += R"(, "ledge": [0,-0.1,-0.45,1,0,0], "ledge_climb": false)";
            return reply + "}";
        }
        return R"({"ok": true})";
    }

    void Step(bool duplicate = false) {
        if (!duplicate) tick += frame_ms;
        display += frame_ms;
        xr::StereoFrame frame{nullptr, {{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}}, static_cast<XrTime>(display * 1'000'000)};
        for (std::size_t i = 0; i < 2; ++i) frame.views[i].pose = {{0, 0, 0, 1}, {i ? .03f : -.03f, eyes, 0}};
        frame.view_flags = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT |
                           XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_POSITION_TRACKED_BIT;
        frame.view_tick = tick;
        frame.view_serial = display;
        feed.Send(frame, controls);
    }

    void Wait(int ms) { for (int at = 0; at < ms; at += static_cast<int>(frame_ms)) Step(); }
    float& Y(xr::Hand hand) { return controls.pose[hand].grip.pose.position.y; }
    void Take(xr::Hand hand, float y) {
        controls.input[hand].squeeze = 0;
        Y(hand) = y;
        Wait(60);
        controls.input[hand].squeeze = 1;
        Wait(60);
    }
    void Move(xr::Hand hand, float up, float speed = .6f) {
        const float from = Y(hand);
        const int frames = std::max(1, static_cast<int>(1000 * std::abs(up) / speed / static_cast<float>(frame_ms)));
        for (int i = 1; i <= frames; ++i) {
            Y(hand) = from + up * static_cast<float>(i) / static_cast<float>(frames);
            Step();
        }
    }
    int steps() const { return up_steps + down_steps; }
};

constexpr auto L = xr::Hand::Left, R = xr::Hand::Right;
std::size_t Side(xr::Hand hand) { return hand == R ? 1 : 0; }
xr::Hand Other(xr::Hand hand) { return hand == L ? R : L; }

void HandOverHand() {
    for (const unsigned ms : {8u, 11u, 14u, 17u, 33u}) {
        for (const float metres : {.25f, .35f}) {
            for (const int way : {1, -1}) {
                Player p;
                p.frame_ms = ms;
                p.controls.pose.left.grip.pose.orientation = kThumbIn[0];
                p.controls.pose.right.grip.pose.orientation = kThumbIn[1];
                const float from = p.body;
                auto hand = L;
                for (int i = 0; i < 6; ++i, hand = Other(hand)) {
                    p.Take(hand, way > 0 ? 1.6f : 1.6f - metres);
                    const auto taken = p.drawn[Side(hand)];
                    Check(taken && !taken->rail, "a hand that closes at a rung is drawn on it");
                    const float height = p.Y(hand) + p.body;  // above the foot of the ladder
                    Check(taken && std::abs(std::remainder(taken->along - .03f, .25f)) < .002f, "and on nothing between two of them");
                    Check(taken && std::abs(taken->along - height) < .20f, "but on one before the hand, also while the last step still goes on");
                    p.controls.input[Other(hand)].squeeze = 0;
                    p.Move(hand, static_cast<float>(-way) * metres);
                    const auto kept = p.drawn[Side(hand)];
                    Check(taken && kept && kept->along == taken->along && kept->aside == taken->aside, "it stays on that very rung");
                    Check(!p.drawn[Side(Other(hand))], "and the open hand is the player's");
                    Check(!p.buttons && !p.triggers && !p.left_x, "a fist on a rung presses nothing in the game");
                }
                p.Wait(900);
                const float climbed = (p.body - from) * static_cast<float>(way);
                if (std::abs(climbed - 6 * metres) > .30f) std::fprintf(stderr, "%u ms, %.2f m, way %d: %.2f m\n", ms, metres, way, climbed);
                Check(std::abs(climbed - 6 * metres) <= .30f, "the player climbs as far as the hands pull");
                Check(way > 0 ? !p.down_steps : !p.up_steps, "and never the other way");
                Check(!p.left_y, "and rests at the end");
            }
        }
    }
}

void OnTheRails() {
    for (const auto hand : {L, R}) {
        Player p;
        const float out = hand == R ? 1.f : -1.f;
        p.controls.pose[hand].grip.pose.position.x = out * .25f;
        p.controls.pose[hand].grip.pose.orientation = kThumbUp;
        p.Take(hand, 1.47f);
        const auto taken = p.drawn[Side(hand)];
        Check(taken && taken->rail && std::abs(taken->aside - out * kWidth / 2) < .001f, "a fist beside the rungs holds the rail");
        Check(taken && std::abs(taken->along - (p.body + 1.47f)) < .01f, "at the height where it closed");
        const float from = p.body;
        p.Move(hand, -.28f);
        p.Wait(900);
        const auto kept = p.drawn[Side(hand)];
        Check(kept && kept->rail && kept->along == taken->along, "and stays there");
        Check(std::abs(p.body - from - kStep) < .01f && p.up_steps == 1, "while the player goes up by it");
    }
}

// Fists at the width of the shoulders, as he climbs in life.
void OnANarrowLadder() {
    for (const bool thumb_up : {true, false}) {
        for (const int way : {1, -1}) {
            Player p;
            p.width = kNarrow;
            for (const auto hand : {L, R}) {
                auto& grip = p.controls.pose[hand].grip.pose;
                grip.position.x = hand == R ? .25f : -.25f;
                grip.orientation = thumb_up ? kThumbUp : kThumbIn[Side(hand)];
            }
            const float from = p.body;
            auto hand = L;
            for (int i = 0; i < 6; ++i, hand = Other(hand)) {
                p.Take(hand, way > 0 ? 1.6f : 1.3f);
                const auto taken = p.drawn[Side(hand)];
                Check(taken && std::abs(taken->aside) < kNarrow / 2 + .001f, "a fist beside a narrow ladder is drawn on it");
                p.controls.input[Other(hand)].squeeze = 0;
                p.Move(hand, static_cast<float>(-way) * .3f);
            }
            p.Wait(900);
            Check(std::abs((p.body - from) * static_cast<float>(way) - 1.8f) <= .30f, "and climbs it");
        }
    }
}

// Whatever keeps the bars out of reach, he is not stuck: a stroke of the arm is a step, as without them.
void TheStrokeWithoutABar() {
    for (const bool known : {true, false}) {
        for (const int way : {1, -1}) {
            Player p;
            p.width = kNarrow;
            p.placed = known;
            p.ahead = .95f;  // as the upright view had it before the lean
            p.controls.pose[R].grip.pose.position.x = .25f;
            p.Wait(400);  // a place that was said before is still good for a moment
            for (int i = 1; i <= 3; ++i) {
                p.Take(R, way > 0 ? 1.75f : 1.4f);
                p.Move(R, static_cast<float>(-way) * .3f);
                p.Wait(900);
                Check((way > 0 ? p.up_steps : p.down_steps) == i && p.steps() == i, "each stroke is one step");
                Check(!p.drawn[1], "and the hand is the player's");
            }
        }
    }
    Player lost;
    lost.Take(R, 1.75f);
    Check(lost.drawn[1].has_value(), "on a bar");
    lost.controls.pose[R].grip.pose.position.z = .2f;
    lost.Wait(100);
    lost.controls.pose[R].grip.pose.position.z = -.42f;
    lost.Wait(100);
    lost.Move(R, -.3f);
    lost.Wait(900);
    Check(!lost.steps() && !lost.drawn[1], "a fist that lost its bar opens before it does either");
}

void TheWholeBodyMoves() {
    Player p;
    p.Take(R, 1.6f);
    for (const float by : {-.4f, .4f}) {
        for (int i = 0; i < 70; ++i) {
            p.eyes += by / 70;
            p.Y(R) += by / 70;
            p.Step();
        }
        p.Wait(900);
        Check(!p.steps() && p.drawn[1], "a squat climbs nothing");
    }
    p.Move(R, -.28f);
    p.Wait(900);
    Check(p.up_steps == 1 && p.steps() == 1, "and an arm still does");
}

void LettingGo() {
    Player p;
    p.Take(R, 1.6f);
    const auto ticks = p.feed.TakeTicks();
    Check(ticks.right.amplitude > 0 && !(ticks.left.amplitude > 0), "the hand that takes a rung feels it");
    Check(!(p.feed.TakeTicks().right.amplitude > 0), "once");
    p.Move(R, -.2f);
    Check(p.left_y == 32767, "the pull climbs");
    p.controls.input.right.squeeze = 0;
    p.Step();
    Check(!p.left_y && !p.drawn[1], "an open hand is free, and pushes no more, in the same frame");
    p.Wait(600);
    const float at = p.body;
    p.Move(R, -.4f);
    p.Wait(600);
    Check(p.body == at && !p.drawn[1], "and pulls nothing");
    // Hanging still, by both hands or by none, is the game's own rest.
    p.Take(L, 1.5f);
    p.Take(R, 1.6f);
    p.Wait(3000);
    Check(p.body == at && p.drawn[0] && p.drawn[1] && !p.left_y, "two hands that rest hang there");
}

void AMenuInTheClimb() {
    for (const bool panel : {true, false}) {
        Player p;
        p.Take(R, 1.6f);
        p.Move(R, -.2f);
        if (panel) p.feed.Hold(true);
        else p.controls.focused = false;
        p.Wait(600);
        const float at = p.body;
        const int steps = p.steps();
        p.Move(R, -.3f);
        p.Wait(600);
        Check(p.body == at && p.steps() == steps && !p.drawn[1], "nothing climbs behind a menu, and no hand is held");
        if (panel) p.feed.Hold(false);
        else p.controls.focused = true;
        p.Move(R, -.3f);
        p.Wait(600);
        Check(p.body == at && !p.drawn[1], "a hand closed since before it has to take the ladder again");
        p.Take(R, 1.6f);
        p.Move(R, -.28f);
        p.Wait(900);
        Check(p.steps() == steps + 1 && p.drawn[1], "and then climbs");
    }
}

void TheStick() {
    for (const float push : {.7f, -.7f}) {
        Player p;
        p.Take(R, 1.6f);
        p.Move(R, -.05f);
        p.controls.input.left.stick_y = push;
        p.Wait(60);
        const int alone = p.left_y;
        p.Move(R, -.3f);
        Check(p.left_y == alone && (alone > 0) == (push > 0) && std::abs(alone) > 5500 && std::abs(alone) < 32767, "the stick alone climbs while it is pushed");
        p.controls.input.left.stick_y = 0;
        p.Step();
        Check(!p.left_y, "and nothing is left over when it is let go");
        p.Wait(900);
        const float at = p.body;
        p.Take(R, 1.6f);
        p.Move(R, -.28f);
        p.Wait(900);
        Check(p.body > at + .2f, "the hands take over again");
    }
    // The maintainer's left stick says 0.10 to 0.25 when nobody pushes it.
    for (const float worn : {.25f, -.25f}) {
        Player p;
        p.controls.input.left.stick_y = worn;
        p.controls.input.left.thumb_touch = true;
        p.Take(R, 1.6f);
        const float from = p.body;
        p.Wait(600);
        Check(p.body == from, "a worn stick at rest does not climb");
        p.Move(R, -.28f);
        p.Wait(900);
        Check(std::abs(p.body - from - kStep) < .01f, "and does not keep the hands from it");
    }
}

// The player's choice: no stick on a ladder. Both ends are reached by the hands, and the stick is back when they cannot climb.
void OnlyTheHands() {
    for (const float push : {1.f, -1.f}) {
        {
            Player p;
            p.top = 30;  // its end is out of the way
            p.feed.SetImmersiveClimbing(true);
            p.controls.input.left.stick_y = push;
            p.Wait(600);
            Check(!p.steps() && !p.left_y, "the stick alone does nothing on the ladder");
            p.Take(R, 1.6f);
            p.Move(R, -.28f);
            p.Wait(900);
            Check(p.up_steps && !p.down_steps, "a hand still goes up, whatever the thumb does");
            p.controls.input.right.squeeze = 0;
            p.up_steps = 0;
            p.Take(L, 1.35f);
            p.Move(L, .28f);
            p.Wait(900);
            Check(p.down_steps && !p.up_steps, "and down");
            p.controls.input.left.squeeze = 0;
            p.Wait(100);
            p.controls.pose.right.grip.tracked = p.controls.pose.right.grip.valid = false;
            const int steps = p.steps();
            p.Wait(900);
            Check(p.steps() > steps && (p.left_y > 0) == (push > 0), "the stick climbs while a hand is out of sight");
            p.controls.pose.right.grip.tracked = p.controls.pose.right.grip.valid = true;
            p.Step();
            p.Step();
            Check(!p.left_y, "and not once it is back");
            p.ladder = false;
            p.Step();
            p.Step();
            Check((p.left_y > 0) == (push > 0) && std::abs(p.left_y) > 5500, "off the ladder the stick walks");
        }
        Player p;  // no hand can close on a bar that has no place
        p.placed = false;
        p.top = 30;
        p.feed.SetImmersiveClimbing(true);
        p.controls.input.left.stick_y = push;
        p.Wait(900);
        Check((push > 0 ? p.up_steps && !p.down_steps : p.down_steps && !p.up_steps), "the stick climbs a ladder whose place the game does not give");
        p.placed = true;
        p.Step();
        p.Step();
        Check(!p.left_y, "and not once it gives it");
    }
}

// Up the last steps nothing is left above the hands to pull at, so there the stick goes on, off the top. Down it is still the hands'.
void OverTheTop() {
    for (const auto [under, climbs] : {std::pair{4.f, false}, {3.6f, false}, {3.3f, true}, {2.6f, true}}) {
        Player p;
        p.feed.SetImmersiveClimbing(true);
        p.body = p.top - under;
        p.Wait(50);
        p.controls.input.left.stick_y = 1;
        p.Wait(300);
        Check((p.up_steps > 0) == climbs && !p.down_steps && !p.left_x, "the stick takes him off the top of a ladder, and only there");
        p.controls.input.left.stick_x = 1, p.controls.input.left.stick_y = .5f;
        p.Wait(50);
        Check(!p.left_y && !p.left_x, "not aside");
        p.controls.input.left.stick_x = 0, p.controls.input.left.stick_y = -1;
        p.Wait(900);
        Check(!p.down_steps && !p.left_y, "nor down");
        p.controls.input.left.stick_y = 0;
        const int up = p.up_steps;
        p.Take(R, 1.6f);
        p.Move(R, -.28f);
        p.Wait(900);
        Check(p.up_steps == up + 1, "and the hands climb there as they do below");
    }
}

// 23:02 to 23:26 of the headset session S010: at the last bar, with rock before him, he pulled both hands down ten times.
void TheLastBar() {
    static const std::atomic<double> on{1};
    for (const bool switched : {true, false}) {
        xr::BodyFeed::top_by_pull = switched ? &on : nullptr;
        Player p;
        p.body = p.top - 2.2f;
        p.rock = true;
        int pressed = 0, felt = 0;
        const auto run = [&](int ms, float down = 0) {
            for (int at = 0; at < ms; at += 11) {
                p.Y(L) -= down, p.Y(R) -= down;
                p.body = p.top - 2.2f;  // nothing moves
                p.left = 0;
                p.Step();
                pressed += p.buttons & core::kPadA ? 11 : 0;
                felt += p.feed.TakeTicks().right.amplitude > 0;
            }
        };
        p.Take(L, 1.6f);
        p.Take(R, 1.6f);
        p.feed.TakeTicks();
        run(1000);
        Check(!p.buttons && !felt, "two hands at rest there press nothing");
        for (int i = 0; i < 25 && !pressed; ++i) run(11, .015f);
        Check((pressed > 0) == switched, "both pulled down take the jump");
        if (!switched) continue;
        Check(felt == 1 && p.left_y == 32767 && !p.left_x && !p.triggers, "straight at the ladder, and both hands feel it");
        p.ladder = false;
        run(300);
        Check(p.left_y == 32767 && !p.left_x && pressed >= 130 && pressed <= 180 && !(p.buttons & core::kPadA),
              "in the air the stick still goes there, and the button has been let go");
        run(400);
        Check(!p.left_y && !(p.buttons & core::kPadA), "and then he stands where he stands");
        p.ladder = true;
        run(300);
        Check(!p.left_y && !(p.buttons & core::kPadA), "the same fists do nothing when the game has him on the ladder again");
    }
    xr::BodyFeed::top_by_pull = nullptr;
}

void OffTheLadder() {
    Player p;
    p.Take(R, 1.6f);
    p.Move(R, -.2f);
    Check(p.left_y > 0 && p.drawn[1], "climbing");
    p.ladder = false;  // over the top, or on the ground
    p.Step();
    Check(!p.left_y, "the player does not walk on when the ladder ends");
    p.Step();
    Check(!p.drawn[1], "and has the hand back");
    p.Move(R, -.4f);
    p.Wait(300);
    Check(!p.left_y && !p.drawn[1], "nor does a pull walk anybody");
    p.ladder = true;
    p.Wait(100);
    p.Move(R, .3f);
    p.Wait(600);
    Check(!p.left_y && !p.drawn[1], "a fist from before the ladder takes nothing on it");
}

void RepeatedTicksAndLostHands() {
    Player p;
    p.Take(R, 1.6f);
    const float from = p.body;
    for (int i = 0; i < 50; ++i) {
        p.Y(R) -= .28f / 50;
        p.Step(i % 5 == 3);
    }
    p.Wait(900);
    Check(std::abs(p.body - from - kStep) < .01f && p.drawn[1], "a repeated tick neither climbs nor lets go");

    p.Take(R, 1.6f);
    auto& grip = p.controls.pose.right.grip;
    grip.tracked = grip.valid = false;
    const float at = p.body;
    p.Wait(400);
    Check(p.body == at && p.drawn[1] && !p.left_y, "a hand out of sight still hangs on its rung");
    grip.tracked = grip.valid = true;
    p.Wait(100);
    p.Move(R, -.28f);
    p.Wait(900);
    Check(std::abs(p.body - at - kStep) < .01f, "and pulls on when it is back");
    grip.tracked = grip.valid = false;
    p.Wait(1500);
    Check(!p.drawn[1], "but not for ever");
}

// An edge to climb onto and a ladder can be before the player together. One closed hand is only ever on one of them.
void AnEdgeBesideTheLadder() {
    Player on;
    on.edge = true;
    on.Take(L, 1.6f);
    on.Take(R, 1.6f);
    Check(on.drawn[0] && on.drawn[1] && !on.bars, "on a ladder both hands take the rungs, not the edge");
    on.buttons = 0;
    on.Move(R, -.25f);
    Check(!on.buttons && on.body > 5, "and a pull climbs the ladder without asking for the edge");
    on.ladder = false;  // the top, with the edge of the floor before him
    on.Wait(200);
    Check(!on.drawn[0] && !on.drawn[1] && !on.bars, "fists that come off the ladder take no edge");
    on.Move(R, -.2f);
    on.Wait(200);
    Check(!on.buttons, "nor ask for the climb");
    on.Take(R, 1.6f);
    Check(on.bars == 2 && !on.drawn[1], "until they open and close again");

    Player off;
    off.ladder = false;
    off.edge = true;
    off.Wait(60);
    off.Take(L, 1.6f);
    off.Take(R, 1.6f);
    Check(off.bars == 3 && !off.drawn[0] && !off.drawn[1], "off the ladder the edge has them");
    off.ladder = true;
    off.Wait(200);
    Check(!off.bars && !off.drawn[0] && !off.drawn[1], "and on it the same fists hold neither");
    off.Move(L, -.2f);
    off.Wait(300);
    Check(!off.steps() && !off.buttons, "nor climb");
    off.Take(L, 1.6f);
    Check(off.drawn[0] && !off.bars, "until they take a rung");
    Check(!on.both && !off.both, "and no sample ever said both");
}

void WhatTheGameSaysOfTheLadder() {
    const std::string head = R"({"ok": true, "weapon": false, "vehicle": false, "ladder": true, "ladder_spot": [)";
    const auto spot = core::LadderAt(head + "0.01,-6.5,-0.5,1,0,0,0,1,0,0.44,0.03,9,5.25]}");
    Check(spot && spot->foot.y == -6.5f && spot->across.x == 1 && spot->up.y == 1 && spot->width == .44f && spot->first == .03f &&
              spot->top == 9 && spot->body == 5.25f, "the ladder as sent");
    for (const char* bad : {"0.01,-6.5,-0.5,1,0,0,0,1,0,0.44,0.03,9]}", "0.01,-6.5,-0.5,1,0,0,0,1,0,0.44,0.03,9,5.25,1]}",
                            "0.01,nan,-0.5,1,0,0,0,1,0,0.44,0.03,9,5.25]}", "0.01,-6.5,-0.5,2,0,0,0,1,0,0.44,0.03,9,5.25]}",
                            "0.01,-6.5,-0.5,1,0,0,1,0,0,0.44,0.03,9,5.25]}", "0.01,-6.5,-0.5,1,0,0,0,1,0,0.44,0.4,9,5.25]}",
                            "0.01,-6.5,-0.5,1,0,0,0,1,0,0.44,0.03,9,5.25", ""})
        Check(!core::LadderAt(head + bad), "no ladder from a reply that does not say it whole");
    for (const char* reply : {R"({"ok": true, "weapon": false, "vehicle": false, "ladder_spot": [0,-6,-0.5,1,0,0,0,1,0,0.44,0.03,9,5]})",
                              R"({"ok": true, "weapon": true, "vehicle": false, "ladder": true, "ladder_spot": [0,-6,-0.5,1,0,0,0,1,0,0.44,0.03,9,5]})"})
        Check(!core::LadderAt(reply), "nor away from it, or with a weapon out");
}

}  // namespace

int main() {
    HandOverHand();
    OnTheRails();
    OnANarrowLadder();
    TheStrokeWithoutABar();
    TheWholeBodyMoves();
    LettingGo();
    AMenuInTheClimb();
    TheStick();
    OnlyTheHands();
    OverTheTop();
    TheLastBar();
    OffTheLadder();
    RepeatedTicksAndLostHands();
    AnEdgeBesideTheLadder();
    WhatTheGameSaysOfTheLadder();
    return failures != 0;
}
