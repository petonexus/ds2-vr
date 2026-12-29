// Both grips are pressed on the exact frame that first reports cargo or a weapon.
// Check the pad sample that would be consumed on that tick, even if the next sample is already correct.
#include "xr/body_feed.h"

#include "core/body_request.h"

#include <cstdio>
#include <string>
#include <utility>

namespace {

int failures = 0;
enum class Scene { Clear, Cargo, Drawn };

struct Player {
    Scene scene = Scene::Clear;
    xr::ControllerFrame controls{};
    std::uint64_t now = 100;
    std::string pad, report;
    xr::BodyFeed feed{[this](const std::string& request) { return Reply(request); }};

    std::string Reply(const std::string& request) {
        if (request.find(" begin ") != std::string::npos) return R"({"ok": true, "id": 3})";
        if (request.starts_with("pad xr sample")) pad = request;
        if (request.starts_with("arms sample")) {
            if (!report.empty()) return report;
            if (scene == Scene::Drawn)
                return R"({"ok": true, "near": [false, false], "weapon": true, "aim": false, "vehicle": false, "magazine": 43, "bare": false})";
            if (scene == Scene::Cargo)
                return R"({"ok": true, "near": [false, true], "weapon": false, "aim": false, "vehicle": false, "bare": false})";
            return R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false, "bare": true})";
        }
        return R"({"ok": true})";
    }

    Player() {
        controls.focused = true;
        controls.input.left = controls.input.right = {.active = true};
        controls.pose.left.grip = {true, true, {{}, {-.22f, 1.25f, -.20f}}};
        controls.pose.right.grip = {true, true, {{}, {.22f, 1.25f, -.20f}}};
        std::string why;
        if (!feed.Begin(now, 60000, why)) {
            std::fprintf(stderr, "begin failed: %s\n", why.c_str());
            ++failures;
        }
    }

    // The headset draws 90 frames a second and the clock moves 64 times, so the game refuses every third sample as a repeat.
    void Repeat() {
        const auto world = std::exchange(report, R"({"ok": false, "stale": true})");
        Send(8);
        report = world;
    }

    void Send(int later = 0) {
        xr::StereoFrame frame{nullptr, {{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}}, static_cast<XrTime>((now + later) * 1'000'000)};
        for (std::size_t i = 0; i < 2; ++i)
            frame.views[i].pose = {{0, 0, 0, 1}, {i ? .03f : -.03f, 1.7f, 0}};
        frame.view_flags = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT |
                           XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_POSITION_TRACKED_BIT;
        frame.view_tick = now;
        frame.view_serial = now;
        pad.clear();
        feed.Send(frame, controls);
    }

    void Step(const char* why, const char* suffix = "") {
        now += 20;
        Send();
        const auto expected = "pad xr sample 3 " + std::to_string(now) + " 0 0 0 0" + suffix;
        if (pad != expected) {
            std::fprintf(stderr, "%s: expected [%s], got [%s]\n", why, expected.c_str(), pad.c_str());
            ++failures;
        }
    }
};

void Transition(Scene scene, bool physical) {
    Player player;
    player.Step("start empty");
    player.Step("still empty");
    player.scene = scene;
    player.controls.input.left.squeeze = player.controls.input.right.squeeze = 1;
    if (physical) {
        player.controls.input.left.trigger = .4f;
        player.controls.input.right.trigger = .8f;
    }
    const char* keys = physical ? " 0 102 204" : "";
    player.Step(scene == Scene::Drawn ? "weapon appears with squeeze" : "cargo appears with squeeze", keys);
    player.Step("steady after transition", keys);
}

void RopeReservesTheHands() {
    constexpr auto on_rope =
        R"({"ok": true, "weapon": false, "vehicle": false, "near": [false, false], "bare": true, "rope": true})";
    if (core::StrapsClear(on_rope) || core::BareHands(on_rope)) {
        std::fprintf(stderr, "a confirmed rope cannot request backpack or bare hand actions\n");
        ++failures;
    }
}

void IndividualStrap() {
    for (const auto side : xr::kHands) {
        const bool left = side == xr::Hand::Left;
        Player p;
        auto& grip = p.controls.input[side].squeeze;
        auto& pose = p.controls.pose[side].grip.pose.position;
        const std::string context = left ? R"("hands": ["free", "cargo"], "correction": "left")" :
                                           R"("hands": ["cargo", "free"], "correction": "right")";
        p.report = R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false, "backpack": true, )" + context + "}";
        p.Step("arm lease");
        const auto first = p.feed.TakeTicks();
        p.Step("fresh open hand");
        const auto next = p.feed.TakeTicks();
        if (first.left.ms || first.right.ms || next.left.ms || next.right.ms) {
            std::fprintf(stderr, "the hand whose strap is asked for is not the side that pulls, so it feels nothing\n");
            ++failures;
        }
        grip = 1;
        p.Step("closing at the strap does not yet pull it");
        for (int i = 0; i < 5; ++i) {
            pose.y -= .022f;
            p.Step("track the pull at the chest", i >= 3 ? (left ? " 0 255 0" : " 0 0 255") : "");
        }
        p.report.replace(p.report.find("free"), 4, "strap");
        p.Step("the game's own held strap confirms the request", left ? " 0 255 0" : " 0 0 255");
        auto saved = p.report;
        p.report.replace(p.report.find("strap"), 5, "unknown");
        p.Step("unknown hand state cancels the request on the delivery frame");
        p.report = saved;
        p.Step("recovering while closed does not resume the request");
        grip = 0;
        p.Step("a tracked opening does not pull or attack");
    }
}

// S103/057 and 064243/003: a strap that was not taken, once the left and once the right one.
void ARepeatedSampleDoesNotSpendTheOpening() {
    for (const bool opened : {true, false}) {
        Player p;
        auto& squeeze = p.controls.input.left.squeeze;
        auto& height = p.controls.pose.left.grip.pose.position.y;
        p.report = R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false, "backpack": true, "hands": ["free", "free"]})";
        p.Step("arm lease");
        p.Step("open hand at the strap");
        if (!opened) {  // the hand closed elsewhere, and only a repeat has seen it open since
            squeeze = 1;
            height = .8f;
            p.Step("closed away from the strap");
            squeeze = 0;
        }
        p.Repeat();
        squeeze = 1;
        height = 1.25f;
        p.Step("closing at the strap");
        for (int i = 0; i < 5; ++i) {
            height -= .022f;
            p.Step(opened ? "a repeat spent the opening" : "a repeat started an opening", opened && i >= 3 ? " 0 255 0" : "");
        }
        squeeze = 0;
        p.Repeat();
        squeeze = 1;
        p.Step("a repeat that sees the hand open ends the pull");
    }
}

// S024, 35:07 to 35:21 of the voice: six times he held both straps, and the game did not give them on the frame of the
// press. It then marks both hands as trying to guard. That let the triggers go, which freed the hands, which pressed again, 20 times a second.
void TheGameTakesAMomentToGiveTheStraps() {
    const std::string base = R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false, "backpack": true, )";
    const auto free = base + R"("hands": ["free", "free"]})", tries = base + R"("hands": ["busy", "busy"], "guard": [true, true]})";
    Player p;
    p.report = free;
    p.Step("arm lease");
    p.Step("both hands free");
    p.controls.input.left.squeeze = p.controls.input.right.squeeze = 1;
    p.Step("closed on both straps", " 0 255 255");
    p.report = tries;
    for (int i = 0; i < 4; ++i) p.Step("the game tries, so the hands stay closed", " 0 255 255");
    p.report = base + R"("hands": ["strap", "strap"]})";
    p.Step("and gives the straps", " 0 255 255");
    p.report = base + R"("hands": ["busy", "busy"]})";
    p.Step("hands that are busy with something else let go");
    p.report = base + R"("hands": ["busy", "busy"], "guard": [true, false]})";
    p.Step("also with one of them");
    p.report = base + R"("hands": ["cargo", "busy"], "guard": [true, true]})";
    p.Step("a piece in the hand is no strap");
    p.report = tries;
    p.Step("tries again", " 0 255 255");
    p.controls.input.left.squeeze = p.controls.input.right.squeeze = 0;
    p.Step("open hands let go");
}

// Two hands that close on both straps hold them. The wait for a pull at one strap took 0.7 s off nearly every hold of that session.
void BothStrapsNeedNoWait() {
    Player p;
    p.report = R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false, "backpack": true, "hands": ["free", "free"]})";
    p.Step("arm lease");
    p.Step("open hands at the straps");
    p.controls.input.left.squeeze = 1;
    p.Step("one hand waits for its pull");
    p.controls.input.right.squeeze = 1;
    p.Step("both hold at once", " 0 255 255");
    p.Step("and go on", " 0 255 255");
    const auto free = p.report;
    for (const auto* one : {R"("hands": ["busy", "free"], "guard": [true, false])", R"("hands": ["free", "strap"])"}) {
        p.report = free.substr(0, free.find("\"hands\"")) + one + "}";
        for (int i = 0; i < 3; ++i) p.Step("also when the game takes one hand before the other", " 0 255 255");
    }
}

void WaterEffort() {
    Player p;
    const std::string base = R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false, "hands": ["free", "free"])";
    p.report = base + "}";
    p.Step("dry");
    p.Step("arms live");
    p.report = base + R"(, "water_stamina": 89})";
    p.Step("still effort");
    p.feed.TakeTicks();
    p.report = base + R"(, "water_stamina": 87})";
    p.Step("losing stamina in water");
    const auto pulse = p.feed.TakeTicks();
    if (p.feed.water_cues() != 1 || !pulse.left.ms || !pulse.right.ms) {
        std::fprintf(stderr, "declining water stamina should cue both tracked hands\n");
        ++failures;
    }
    p.report = base + "}";
    p.Step("shore");
    const auto shore = p.feed.TakeTicks();
    if (p.feed.water_cues() != 1 || shore.left.ms || shore.right.ms) ++failures;
}

void WaterBreath() {
    Player p;
    const std::string base = R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false, "hands": ["free", "free"])";
    const auto advance = [&](const char* gauges, unsigned count, bool vibrates) {
        p.report = base + gauges;
        p.Step("water effort only changes feedback");
        const auto pulse = p.feed.TakeTicks();
        if (p.feed.water_cues() != count || bool(pulse.left.ms) != vibrates || bool(pulse.right.ms) != vibrates) {
            std::fprintf(stderr, "unexpected water feedback for %s at %llu ms\n", gauges,
                         static_cast<unsigned long long>(p.now));
            ++failures;
        }
    };
    advance("}", 0, false);
    advance(R"(, "water_stamina": 100})", 0, false);
    advance(R"(, "water_stamina": 100, "water_breath": 98})", 0, false);
    advance(R"(, "water_stamina": 100, "water_breath": 96})", 1, true);
    advance(R"(, "water_stamina": 99, "water_breath": 93})", 1, false);
    for (int i = 0; i < 25; ++i) advance(R"(, "water_stamina": 99, "water_breath": 95})", 1, false);
    advance(R"(, "water_stamina": 98, "water_breath": 91})", 2, true);
    advance("}", 2, false);
    advance(R"(, "water_breath": 60})", 2, false);
    advance(R"(, "water_breath": 101})", 2, false);
    advance(R"(, "water_breath": 10})", 2, false);
}

void OccupiedStraps() {
    Player p;
    const std::string base = R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false, "bare": true)";
    p.report = base + R"(, "hands": ["free", "free"]})";
    p.Step("waiting for the first pose");
    p.Step("both hands free");
    p.controls.input.left.squeeze = p.controls.input.right.squeeze = 1;
    p.report = base + R"(, "hands": ["free", "cargo"]})";
    p.Step("held cargo blocks a pair of grips in the first conflicting frame");
    p.report = base + R"(, "hands": ["free", "unknown"]})";
    p.Step("an unknown hand cannot substitute a trigger");
    p.report = base + R"(, "hands": ["free", "freeish"]})";
    p.Step("invalid hand token cannot become free");
}

void Panel() {
    Player player;
    player.Step("start empty");
    player.controls.input.left.squeeze = player.controls.input.right.squeeze = .9f;
    player.Step("both straps in the world", " 0 255 255");
    // Panel::Rest keeps the closed grips to prevent a drop, with both real triggers at zero.
    player.feed.Hold(true);
    player.Step("panel keeps the grip curls without synthesizing triggers");
    player.feed.Hold(false);
    player.Step("straps resume in clear space", " 0 255 255");
}

}  // namespace

int main() {
    for (const auto scene : {Scene::Drawn, Scene::Cargo}) {
        Transition(scene, false);
        Transition(scene, true);
    }
    Panel();
    RopeReservesTheHands();
    IndividualStrap();
    ARepeatedSampleDoesNotSpendTheOpening();
    TheGameTakesAMomentToGiveTheStraps();
    BothStrapsNeedNoWait();
    WaterEffort();
    WaterBreath();
    OccupiedStraps();
    return failures ? 1 : 0;
}
