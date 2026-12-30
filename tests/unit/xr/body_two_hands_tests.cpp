// A ladder that both hands hold and lay, from the poses of the controllers to the aim and the triggers that the game gets.
#include "body_fixture.h"

#include <array>
#include <atomic>
#include <cmath>
#include <numbers>
#include <string>

namespace {

std::atomic<double> g_both = 1, g_left = 1;

// A player with the ladder's preview up. The left hand is near him and higher, the right one far and lower.
struct Builder {
    Game game;
    xr::BodyFeed feed{game.Ask()};
    xr::ControllerFrame hands;
    int now = 1000;
    core::Vec3 left{-.05f, 1.2f, -.25f}, right{.05f, 1.0f, -.65f};
    core::Quat wrist{};
    float head_yaw = 0, pitch = 0;
    core::Vec3 lean{};
    unsigned epoch = 0;
    bool aim_tracked = true;
    int pressed = 0, presses = 0;  // frames with the right trigger down, and how often it went down
    bool down = false;

    explicit Builder(int tool = 107, const char* more = R"(, "builder_accepts": true, "builder_long": false)", bool finger = true) {
        xr::BodyFeed::lay_by_both = &g_both;
        game.first_person = true;
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        std::string why;
        Check(feed.Begin(now, 60000, why), "begin with a ladder");
        game.armed = true;
        game.firearm = ", \"builder\": " + std::to_string(tool) + R"(, "builder_ready": true, "builder_hand": true)" + more;
        Run(6);
        if (!finger) return;
        hands.input.left.trigger = 1;
        Run(30);
        Check(Triggers(game) == std::pair{255, 0}, "the preview is up");
    }
    void Run(int frames) {
        for (int i = 0; i < frames; ++i) {
            hands.pose.left.grip = {true, true, {{}, left}};
            hands.pose.right.grip = hands.pose.right.aim = {true, true, {wrist, right}};
            hands.pose.right.aim.tracked = aim_tracked;
            auto frame = Frame(now, head_yaw);
            frame.view_epoch = epoch;
            const auto q = core::Multiply({0, head_yaw, 0, std::sqrt(1 - head_yaw * head_yaw)},
                                          {std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)});
            for (auto& view : frame.views) {
                view.pose.orientation = {q.x, q.y, q.z, q.w};
                view.pose.position.x += lean.x;
                view.pose.position.y += lean.y;
                view.pose.position.z += lean.z;
            }
            feed.Send(frame, hands);
            const bool is = Triggers(game).second > 30;
            pressed += is, presses += is && !down;
            down = is;
            now += 11;
        }
    }
    void Close() { hands.input.left.squeeze = hands.input.right.squeeze = 1, Run(20); }
    void OpenLeft() { hands.input.left.squeeze = hands.input.left.trigger = 0; }
    void OpenRight() { hands.input.right.squeeze = 0; }
    // The place of the aim that the game got.
    core::Pose Ray() const {
        std::istringstream words(Sent(game, "arms"));
        core::Pose ray;
        auto& q = ray.orientation;
        auto& at = ray.position;
        for (std::string word; words >> word;)
            if (word == "aim" && words >> at.x >> at.y >> at.z >> q.x >> q.y >> q.z >> q.w) return ray;
        Check(false, "the arms get an aim: " + Sent(game, "arms"));
        return {};
    }
    core::Vec3 Aim() const { return Ray().position; }
};

void SweepLadder() {
    constexpr float degree = std::numbers::pi_v<float> / 180;
    const auto head = [](float yaw) { return core::Quat{0, std::sin(yaw / 2), 0, std::cos(yaw / 2)}; };
    for (const float start : {0.f, 173.f, -173.f}) {
        const auto base = core::HeadForward(head(start * degree));
        core::LadderSight sight(head(start * degree));
        for (const int side : {1, -1}) {
            float last = 0;
            for (int step = 0; step <= 180; ++step) {
                sight.Turn(head((start + side * step) * degree));
                const auto aim = core::HeadForward(sight.Orientation());
                const float angle = std::abs(std::atan2(core::Cross(base, aim).y, core::Dot(base, aim))) / degree;
                Check(angle >= step - .01f && angle <= step + 10.01f, "bounded assistance relative to the pull, including across north");
                if (step) Check(angle > last && angle - last < 2, "no reversals or jumps through the assisted turn");
                last = angle;
            }
            sight.Turn(head(start * degree));
            Check(core::Length(core::HeadForward(sight.Orientation()) - base) < .001f, "no drift back at the starting angle");
        }
    }
}

void LookUpFromBase() {
    Builder head(107, R"(, "builder_accepts": true)", false);
    head.feed.SetLadderPlacement(core::LadderPlacement::Head);
    head.pitch = -.4f;
    head.Run(5);
    head.hands.input.left.trigger = 1;
    head.Run(5);
    const auto forward = [&] { return core::Rotate(head.Ray().orientation, {0, 0, -1}); };
    const auto base = forward();
    Check(head.feed.HeadLadderPreview() && std::abs(base.y - std::sin(-.4f)) < .001f, "choose the base before pressing the left trigger");
    for (float pitch : {0.f, .5f, 1.2f, 1.5707963f}) {
        head.pitch = pitch;
        head.Run(3);
        Check(core::Length(forward() - base) < .001f && core::Length(head.Aim()) < .001f,
              "looking up the ladder keeps the same base ray");
        const auto dot = head.feed.HeadLadderPreview();
        Check(dot && core::Length(core::Rotate(*dot, {0, 0, -1}) - base) < .001f, "the binocular dot stays on the placement ray");
    }
    head.pitch = .65f;
    head.head_yaw = .25f;
    head.lean = {.11f, -.04f, -.07f};
    head.Run(5);
    Check(forward().x < -.4f && std::abs(forward().y - base.y) < .001f && core::Length(head.Aim() - head.lean) < .002f,
          "turning and leaning still move the aim without changing elevation");
    head.hands.input.left.trigger = .09f;
    head.Run(3);
    Check(head.feed.HeadLadderPreview() && std::abs(forward().y - base.y) < .001f, "relaxing the trigger above release keeps the ray");
    head.hands.input.left.trigger = 1;
    ++head.epoch;
    head.Run(5);
    Check(!head.feed.HeadLadderPreview() && Triggers(head.game) == std::pair{0, 0}, "recentering cancels the old preview");
    head.hands.input.left.trigger = 0;
    head.Run(3);
    head.hands.input.left.trigger = 1;
    head.Run(4);
    Check(head.feed.HeadLadderPreview() && std::abs(forward().y) < .001f && std::abs(forward().x) < .001f &&
              core::Length(head.Aim()) < .002f, "starting above the horizon uses the new level heading and origin");
    Check(core::Rotate(*head.feed.HeadLadderPreview(), {0, 0, -1}).x < -.45f, "the dot uses the new tracking reference");
    head.hands.input.left.trigger = 0;
    head.pitch = -.2f;
    head.Run(4);
    head.hands.input.left.trigger = 1;
    head.Run(4);
    head.pitch = .8f;
    head.hands.input.right.trigger = 1;
    head.Run(3);
    Check(head.presses == 1 && !head.feed.HeadLadderPreview() && std::abs(forward().y - std::sin(-.2f)) < .001f,
          "a fresh pull sets a different slope and keeps it through confirmation");
}

void HeldGripsAcrossModeChange() {
    using enum core::LadderPlacement;
    Builder player(107, R"(, "builder_accepts": true, "builder_long": false)", false);
    player.feed.SetLadderPlacement(Head);
    player.pitch = -.4f;
    player.Run(5);
    player.hands.input.left.trigger = 1;
    player.Close();
    Check(player.feed.HeadLadderPreview() && Triggers(player.game) == std::pair{255, 0},
          "the player is checking the ladder with both grips closed and only LT down");

    // Change the setting through the panel. No grip closes again and RT is never touched.
    player.feed.Hold(true);
    player.Run(2);
    player.feed.SetLadderPlacement(Immersive);
    player.Run(2);
    player.feed.Hold(false);
    player.Run(5);
    player.hands.input.left.trigger = 0;
    bool reopened = false;
    for (int i = 0; i < 8; ++i) {
        player.Run(1);
        reopened |= Triggers(player.game).first > 30;
    }
    player.OpenLeft();
    player.OpenRight();
    player.Run(60);
    Check(player.presses == 0, "opening grips inherited from head mode cannot place a ladder");
    Check(!reopened, "letting go of LT in the new mode cannot synthesize another preview");

    // A genuinely new grip must still work, so suppressing all placement is no fix.
    player.Close();
    player.Run(20);  // 440 ms in all, beyond the left-hand tap when LeftAlone enabled it
    Check(Triggers(player.game) == std::pair{255, 0}, "fresh grips start the immersive preview");
    player.OpenLeft();
    player.OpenRight();
    player.Run(60);
    Check(player.presses == 1 && Triggers(player.game) == std::pair{0, 0}, "the new grip places exactly once");
}

void InterruptedLadderGrips() {
    using enum core::LadderPlacement;
    for (const auto mode : {Immersive, Stabilized}) {
        Builder player(108, R"(, "builder_accepts": true)", false);
        player.feed.SetLadderPlacement(mode);
        player.Run(4);
        player.hands.input.left.trigger = 1;
        player.Close();
        Check(Triggers(player.game) == std::pair{255, 0}, "LT starts a preview before the interruption");
        if (mode == Immersive) {
            player.feed.Hold(true);
            player.Run(2);
            player.feed.Hold(false);  // no mode change
        } else player.feed.SetLadderPlacement(Immersive);  // no panel sample
        player.Run(4);
        player.hands.input.left.trigger = .09f;
        player.Run(4);
        Check(!player.feed.kept_aim() && Triggers(player.game) == std::pair{0, 0},
              "an interrupted LT cannot take the grips back in the trigger dead band");
        player.OpenLeft();
        player.OpenRight();
        player.Run(60);
        Check(!player.presses, "opening the old grips does not confirm");
        player.hands.input.left.trigger = 1;
        player.Run(1);
        Check(Triggers(player.game) == std::pair{255, 0}, "a fresh LT works on its first sample");
        player.hands.input.right.trigger = 1;
        player.Run(2);
        Check(player.presses == 1 && Triggers(player.game) == std::pair{255, 255}, "a fresh RT confirms normally");
    }

    Builder item;
    item.Close();
    item.hands.input.left.trigger = 0;
    item.Run(6);
    Check(item.feed.kept_aim() && Triggers(item.game) == std::pair{255, 0}, "both hands keep a valid preview after LT rises");
    const auto ladder = item.game.firearm;
    item.game.firearm += R"(, "builder_changed": true)";
    item.Run(1);
    item.game.firearm = ladder;  // another instance of the same model
    item.Run(8);
    Check(!item.feed.kept_aim() && Triggers(item.game) == std::pair{0, 0}, "old grips cannot reopen the replacement ladder");
    item.OpenLeft();
    item.OpenRight();
    item.Run(60);
    Check(!item.presses, "the replacement is not placed by the previous grip");
}

void PlacementModes() {
    using enum core::LadderPlacement;
    const auto forward = [](core::Pose ray) { return core::Rotate(ray.orientation, {0, 0, -1}); };
    const auto tilt = [](core::Pose ray) { return core::Rotate(ray.orientation, {1, 0, 0}).y; };
    const auto rolled = core::Multiply({-.2f, 0, 0, std::sqrt(.96f)}, {0, 0, .5f, std::sqrt(.75f)});
    for (float pitch : {-1.f, 1.f}) {
        const auto vertical = core::LevelLadderAim({{pitch * std::sqrt(.5f), 0, 0, std::sqrt(.5f)}, {}});
        Check(std::abs(forward(vertical).y - pitch) < .001f && std::abs(tilt(vertical)) < .001f, "a vertical ray stays finite");
    }
    Builder player;
    player.wrist = rolled;
    player.Run(4);
    const auto original = player.Ray();
    Check(tilt(original) > .7f, "immersive keeps the roll of the wrist");
    player.feed.SetLadderPlacement(Stabilized);
    player.hands.input.left.trigger = 0;
    player.Run(5);
    player.hands.input.left.trigger = 1;
    player.Run(10);
    player.Close();
    const auto stable = player.Ray();
    Check(core::Length(stable.position - original.position) < .001f && core::Length(forward(stable) - forward(original)) < .001f &&
              std::abs(tilt(stable)) < .001f, "stabilized preserves the right ray and removes roll even with both grips held");
    player.OpenLeft();
    player.OpenRight();
    player.Run(30);
    Check(!player.presses && !player.feed.HeadLadderPreview(), "releasing grips cannot commit a stabilized ladder");

    Builder head(108, R"(, "builder_accepts": true)", false);
    head.feed.SetLadderPlacement(Head);
    head.Run(6);
    head.Close();
    Check(!head.feed.HeadLadderPreview() && Triggers(head.game) == std::pair{0, 0}, "grips alone do not start head aiming");
    head.aim_tracked = false;
    head.hands.input.left.trigger = 1;
    head.Run(12);
    const auto straight = head.Ray();
    Check(head.feed.HeadLadderPreview() && core::Length(straight.position) < .01f, "head aiming starts at the eyes without controller aim");
    head.wrist = rolled;
    for (int i = 0; i < 16; ++i) head.right.y -= .016f, head.Run(1);
    head.OpenRight();
    head.hands.input.left.squeeze = 0;
    head.Run(8);
    Check(!head.presses && core::Length(head.Aim() - straight.position) < .001f && core::Length(forward(head.Ray()) - forward(straight)) < .001f,
          "a downward stroke or releasing grips cannot move or place a head-aimed ladder");
    head.head_yaw = .25f;
    head.Run(5);
    Check(forward(head.Ray()).x < -.45f, "turning the head turns the ray");
    head.hands.input.left.primary = true;
    head.Run(2);
    Check((Buttons(head.game) & core::kPadX) && head.feed.HeadLadderPreview() && !head.presses, "X switches length during preview without placing");
    head.hands.input.left.primary = false;
    head.Run(3);
    head.hands.input.right.trigger = 1;
    head.Run(2);
    Check(head.presses == 1 && !head.feed.HeadLadderPreview(), "the trigger confirms the preview and clears its dot");
    head.feed.SetLadderPlacement(Immersive);
    head.aim_tracked = true;
    head.Run(5);
    Check(Triggers(head.game) == std::pair{0, 0}, "changing mode while pressing both triggers requires a fresh pull");
    head.hands.input.left.trigger = head.hands.input.right.trigger = 0;
    head.Run(4);
    head.Close();
    Check(Triggers(head.game) == std::pair{255, 0}, "the original two-grip preview works after switching back");
    head.feed.SetLadderPlacement(Stabilized);
    head.OpenLeft();
    head.OpenRight();
    head.Run(20);
    Check(head.presses == 1 && Triggers(head.game) == std::pair{0, 0}, "changing mode cancels an outstanding two-grip placement");
    head.hands.input.left.trigger = 1;
    head.Run(10);
    head.hands.input.right.trigger = 1;
    head.Run(2);
    Check(head.presses == 2, "the right trigger also confirms stabilized placement");

    Builder gaze(107, R"(, "builder_accepts": true)", false);
    gaze.feed.SetLadderPlacement(Head);
    gaze.pitch = -.4f;
    gaze.Run(5);
    gaze.hands.input.left.trigger = .7f;
    gaze.Run(5);
    const auto slope = forward(gaze.Ray()).y;
    Check(std::abs(slope - std::sin(gaze.pitch)) < .001f, "look down to set the first slope");
    for (float degrees : {2.f, 22.f, 45.f, 90.f, -2.f, -22.f, -45.f, -90.f, 0.f}) {
        const float angle = degrees * std::numbers::pi_v<float> / 180;
        gaze.head_yaw = std::sin(angle / 2);
        gaze.pitch = .3f;
        gaze.Run(5);
        const auto ray = forward(gaze.Ray());
        const float aim = std::atan2(-ray.x, -ray.z);
        const auto dot = gaze.feed.HeadLadderPreview();
        Check(dot && core::Length(core::Rotate(*dot, {0, 0, -1}) - ray) < .001f && std::abs(ray.y - slope) < .001f,
              "the binocular dot follows the ray and looking up preserves slope");
        Check(aim * angle >= -.001f && std::abs(aim) + .001f >= std::abs(angle),
              "the ray follows the full turn in either direction");
        if (std::abs(degrees) == 22.f) {
            // The horizontal chords previously observed at 22 and 45 degrees imply about a 56 cm radius.
            // This models that short preview only. The game still solves the actual terrain.
            Check(2 * .56f * std::sin(std::abs(aim) / 2) >= .30f, "a moderate turn sweeps 30 cm even on a short preview");
        }
        if (std::abs(degrees) <= 2 || std::abs(degrees) >= 90)
            Check(std::abs(aim - angle) < .001f, "fine corrections, returning to centre and wide turns remain one-to-one");
    }
    Check(!gaze.presses, "looking around does not place the ladder");

    for (const auto mode : {Head, Stabilized, Immersive}) for (bool released : {false, true}) {
        Builder repeat(107, R"(, "builder_accepts": true)", false);
        repeat.feed.SetLadderPlacement(mode);
        repeat.pitch = -.4f;
        repeat.Run(5);
        repeat.hands.input.left.trigger = .13f;
        repeat.Run(5);
        Check(Triggers(repeat.game).first > 30, "the ladder has a live preview");
        // The next XR sample is real, even though the game has already consumed this tick.
        repeat.now -= 11;
        repeat.game.silent = repeat.game.reject_pad = true;
        repeat.hands.input.left.trigger = released ? .05f : .09f;
        repeat.hands.input.right.trigger = .15f;
        repeat.Run(1);
        repeat.game.silent = repeat.game.reject_pad = false;
        repeat.pitch = -.37f;
        repeat.hands.input.left.trigger = .13f;
        repeat.Run(3);
        if (!released) {
            Check(repeat.presses == 1, "easing a trigger inside the hold band preserves the current preview");
            continue;
        }
        Check(!repeat.presses, "a release between game ticks cannot confirm a different ladder preview");
        repeat.hands.input.right.trigger = 0;
        repeat.Run(3);
        repeat.hands.input.right.trigger = .15f;
        repeat.Run(2);
        Check(repeat.presses == 1, "a fresh pull confirms once after the preview returns");
    }

    Builder lost(107, R"(, "builder_accepts": true)", false);
    lost.feed.SetLadderPlacement(Head);
    lost.Run(5);
    lost.hands.input.left.trigger = 1;
    lost.Run(6);
    lost.hands.focused = false;
    lost.Run(3);
    Check(!lost.feed.HeadLadderPreview(), "losing focus clears the aiming dot");
    lost.hands.input.right.trigger = 1;
    lost.hands.focused = true;
    lost.Run(10);
    Check(!lost.presses, "a held trigger cannot commit after tracking resumes");

    Builder anchor(110);
    anchor.feed.SetLadderPlacement(Head);
    anchor.wrist = rolled;
    anchor.Run(4);
    Check(!anchor.feed.HeadLadderPreview() && tilt(anchor.Ray()) > .7f && Triggers(anchor.game).first == 255,
          "anchors still follow the right hand");
}

void Lays() {
    Builder player;
    const auto one = player.Aim();
    player.Close();
    const auto both = player.Aim();
    Check(core::Length(both - one - core::Vec3{-.05f, .1f, .2f}) < .01f, "the ladder is held in the middle between the hands");
    player.OpenLeft();
    player.Run(20);
    Check(Triggers(player.game) == std::pair{255, 0}, "one open hand lays nothing, and the preview stays");
    for (int i = 0; i < 20; ++i) player.right.y -= .015f, player.Run(1);
    Check(core::Length(player.Aim() - both) < .001f, "at its spot, wherever the hands go now");
    player.OpenRight();
    player.Run(20);
    Check(player.presses == 1 && player.pressed >= 12 && player.pressed <= 15, "the second one lays it, with one press");
    player.Run(60);
    Check(player.presses == 1 && Triggers(player.game) == std::pair{0, 0}, "and then both triggers are up");
}

void LaysNothing() {
    const auto open = [](Builder& player) {
        player.OpenLeft();
        player.OpenRight();
        player.Run(60);
        return player.presses;
    };
    Builder refused(107, R"(, "builder_accepts": false, "builder_long": false)");
    refused.Close();
    Check(!open(refused) && Triggers(refused.game) == std::pair{0, 0}, "a spot that the game refuses is not taken");
    Builder anchor(110, R"(, "builder_accepts": true)");
    anchor.Close();
    Check(!open(anchor), "an anchor is no ladder");
    Builder length;
    length.Close();
    length.hands.input.left.squeeze = length.hands.input.right.squeeze = 0;
    length.Run(100);
    Check(!length.presses && Triggers(length.game) == std::pair{255, 0}, "open hands with the trigger held go on with the preview");
    Builder side;
    side.left = {-.2f, 1.1f, -.45f}, side.right = {.2f, 1.1f, -.45f};
    side.Close();
    Check(open(side) == 1 && Triggers(side.game) == std::pair{0, 0}, "hands side by side, as for the length, lay it as well when all is let go");
    Builder beside;
    beside.left = {-.2f, 1.1f, -.45f}, beside.right = {.2f, 1.1f, -.45f};
    beside.Close();
    beside.hands.input.left.squeeze = beside.hands.input.right.squeeze = 0;
    for (int i = 0; i < 18; ++i) beside.right.y -= .017f, beside.Run(1);
    beside.Run(20);
    Check(!beside.presses && Triggers(beside.game) == std::pair{255, 0}, "nor does one that falls as it opens, with the trigger held");
    Builder falls;
    falls.Close();
    falls.OpenRight();
    for (int i = 0; i < 18; ++i) falls.right.y -= .017f, falls.Run(1);
    falls.Run(20);
    Check(!falls.presses, "a hand that opens and falls is no stroke");
    g_both = 0;
    Builder off;
    const auto one = off.Aim();
    off.Close();
    Check(core::Length(off.Aim() - one) < .001f, "with the switch off the right hand aims as before");
    Check(!open(off) && Triggers(off.game) == std::pair{0, 0}, "and open hands lay nothing");
    g_both = 1;
}

// Both grips and no trigger (25 December 2026). The right hand holds the ladder since the wheel.
void GripsAlone() {
    Builder finger;
    finger.left = {-.15f, 1.1f, -.45f}, finger.right = {.15f, 1.1f, -.45f};
    finger.Run(20);
    const auto one = finger.Aim();
    Builder player(107, R"(, "builder_accepts": true, "builder_long": false)", false);
    player.left = {-.15f, 1.1f, -.45f}, player.right = {.15f, 1.1f, -.45f};
    player.hands.input.right.squeeze = 1;
    player.Run(30);
    Check(Triggers(player.game) == std::pair{0, 0}, "one closed hand shows nothing");
    player.hands.input.left.squeeze = 1;
    player.Run(20);
    Check(Triggers(player.game) == std::pair{255, 0}, "the second one shows the preview, without a trigger");
    Check(core::Length(player.Aim() - one) < .001f, "where the right hand points");
    Check(!(Buttons(player.game) & (core::kPadLeftShoulder | core::kPadRightShoulder)), "and the grips press nothing else");
    int swaps = 0;
    for (int i = 0; i < 30; ++i) player.left.x -= .01f, player.Run(1), swaps += (Buttons(player.game) & core::kPadX) != 0;
    player.Run(5);
    Check(swaps > 0, "hands that go apart ask for the long one");
    // The game loses the preview for a moment, as a hitch does: only a new pull brings it back, and he pulls nothing.
    const auto firearm = player.game.firearm;
    player.game.firearm = R"(, "builder": 107, "builder_ready": false, "builder_hand": false)";
    player.Run(3);
    player.game.firearm = firearm;
    player.Run(4);
    Check(Triggers(player.game) == std::pair{255, 0}, "a preview that went away comes back by itself");
    player.hands.input.left.squeeze = player.hands.input.right.squeeze = 0;
    player.Run(60);
    Check(player.presses == 1 && Triggers(player.game) == std::pair{0, 0}, "letting go lays it, with one press");

    // 21:55 to 21:59 of S010: the right one took it by the grip and never opened, so the wheel still keeps its grip from the game.
    Builder wheel(107, R"(, "builder_accepts": true, "builder_long": false)", false);
    wheel.left = {-.05f, 1.32f, -.46f}, wheel.right = {.22f, 1.27f, -.34f};
    wheel.feed.SetWheel(false, 1);
    wheel.Run(30);
    wheel.hands.input.left.squeeze = 1;
    wheel.Run(20);
    Check(Triggers(wheel.game) == std::pair{255, 0}, "a hand that holds the ladder since the wheel is a closed one");
    wheel.hands.input.left.squeeze = 0;
    wheel.feed.SetWheel(false, 0);
    wheel.Run(60);
    Check(wheel.presses == 1 && Triggers(wheel.game) == std::pair{0, 0}, "and letting go with both lays it");

    Builder straps(107, R"(, "builder_accepts": true, "builder_long": false)", false);
    straps.left = {-.15f, 1.4f, .02f}, straps.right = {.13f, 1.4f, .02f};
    straps.Close();
    Check(Triggers(straps.game).second == 0, "hands on the chest straps hold no ladder");
    straps.hands.input.left.squeeze = straps.hands.input.right.squeeze = 0;
    straps.Run(60);
    Check(!straps.presses, "and lay none as they let go");

    Builder anchor(110, R"(, "builder_accepts": true)", false);
    anchor.Close();
    Check(Triggers(anchor.game) == std::pair{0, 0}, "an anchor is planted as before");
    g_both = 0;
    Builder off(107, R"(, "builder_accepts": true, "builder_long": false)", false);
    off.Close();
    Check(Triggers(off.game) == std::pair{0, 0}, "and with the switch off the grips show nothing");
    g_both = 1;
}

// The left hand alone, on the ladder that the right one carries (26 December 2026).
void LeftAlone() {
    xr::BodyFeed::lay_by_left = &g_left;
    const auto hand = [](const Builder& player, bool right) {  // where the game draws it
        std::istringstream words(Sent(player.game, "arms"));
        std::string word;
        for (int i = 0; i < 11 + right * 10; ++i) words >> word;  // arms sample ID TIME, the head, and a hand with its three curls
        core::Vec3 at;
        words >> at.x >> at.y >> at.z;
        return at;
    };
    const auto curls = [](const Builder& player, bool right) {
        std::istringstream words(Sent(player.game, "arms"));
        std::string word;
        for (int i = 0; i < 18 + right * 10; ++i) words >> word;
        std::array<float, 3> all{};
        for (auto& curl : all) words >> curl, curl = std::round(curl * 1000) / 1000;
        return all;
    };
    Builder player(107, R"(, "builder_accepts": true, "builder_long": false)", false);
    player.right = {.12f, 1.05f, -.32f}, player.left = player.right + core::Vec3{-.25f, .05f, -.05f};
    player.Run(30);
    Check(Triggers(player.game) == std::pair{0, 0}, "nothing shows by itself");
    player.hands.input.left.squeeze = 1;
    player.Run(3);
    Check(Triggers(player.game) == std::pair{255, 0}, "the left hand closes on the ladder and the preview shows");
    Check(!(Buttons(player.game) & core::kPadLeftShoulder), "and its grip is no button");
    const auto held = hand(player, false) - hand(player, true);
    Check(curls(player, false) == std::array{.85f, .85f, .85f}, "with every finger round it");
    Check(curls(player, true) == std::array{0.f, 0.f, 0.f}, "and the open right hand stays open");
    int swaps = 0;
    for (int i = 0; i < 30; ++i) player.left.x -= .01f, player.Run(1), swaps += (Buttons(player.game) & core::kPadX) != 0;
    Check(swaps > 0, "pulled away from the open right hand it asks for the long one");
    Check(core::Length(hand(player, false) - hand(player, true) - held) < .002f, "and its glove stays on the ladder");
    player.right = player.right + core::Vec3{.1f, .1f, -.1f};
    player.Run(20);
    Check(core::Length(hand(player, false) - hand(player, true) - held) < .002f, "which goes with the right one");
    player.hands.input.left.squeeze = 0;
    player.Run(60);
    Check(player.presses == 1 && Triggers(player.game) == std::pair{0, 0}, "open, it lays the ladder, with one press");
    Check(core::Length(hand(player, false) - hand(player, true) - held) > .1f, "and the glove is his hand again");

    Builder wheel(107, R"(, "builder_accepts": true, "builder_long": false)", false);
    wheel.right = player.right, wheel.left = player.right + core::Vec3{-.25f, .05f, -.05f};
    wheel.Run(30);
    wheel.feed.SetWheel(true, 0);
    wheel.hands.input.left.squeeze = 1;
    wheel.Run(20);
    Check(Triggers(wheel.game) == std::pair{0, 0}, "not while the wheel of items is open");
    g_left = 0;
    Builder off(107, R"(, "builder_accepts": true, "builder_long": false)", false);
    off.right = wheel.right, off.left = wheel.left;
    off.Run(30);
    off.hands.input.left.squeeze = 1;
    off.Run(20);
    Check(Triggers(off.game) == std::pair{0, 0}, "nor with the switch off");
    g_left = 1;
}

void LostProjectButton() {
    Builder b(104);
    auto& left = b.hands.input.left;
    const auto changes = [&] { return std::count(b.game.requests.begin(), b.game.requests.end(), "gun project next"); };
    left.primary = true;
    b.Run(3);
    Check(changes() == 1, "X selects a new PCC project");
    left.primary_inactive = true;
    left.primary = false;
    b.Run(3);
    left.primary_inactive = false;
    left.primary = true;
    b.Run(35);
    Check(changes() == 1, "a disconnected X is not a release and a second project");
    left.primary = false;
    b.Run(2);
    left.primary = true;
    b.Run(2);
    Check(changes() == 2, "a deliberate new press still cycles the project");
    left.primary_inactive = true;
    left.primary = false;
    left.trigger = 0;
    b.game.armed = false;
    b.game.firearm.clear();
    b.Run(35);
    b.hands.input.right.trigger = 1;
    b.Run(3);
    Check(Triggers(b.game).second == 255, "the missing X of a stowed PCC cannot block the next use of the trigger");
}

void OneHand() {
    Builder player;
    player.Run(20);
    player.hands.input.right.trigger = 1;
    player.Run(1);
    Check(Triggers(player.game) == std::pair{255, 255}, "one hand with the trigger lays it as before");
    player.hands.input.right.trigger = 0;
    player.hands.input.left.trigger = 0;
    player.Run(1);
    Check(Triggers(player.game) == std::pair{0, 0}, "and lets go as before");
}

}  // namespace

int main() {
    Lays();
    LaysNothing();
    GripsAlone();
    LeftAlone();
    OneHand();
    PlacementModes();
    LostProjectButton();
    SweepLadder();
    LookUpFromBase();
    HeldGripsAcrossModeChange();
    InterruptedLadderGrips();
    std::puts("both hands lay the ladder");
}
