// When a scene has both eyes, and how the session begins its pairs, with a game that answers as the mod does.
#include "ds2/scene_show.h"

#include "core/sure_press.h"
#include "ds2/eyes.h"
#include "ds2/scene_head.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

namespace {

using decima::SceneFront;
using ds2::SceneLead;
using ds2::SceneWay;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "scene show: %s\n", why);
    std::exit(1);
}

struct Game {
    bool requested = false, restoring = false, sampled = false, refuses = false;
    std::vector<std::string> asked;
    std::string ended;

    std::string Answer(const std::string& request) {
        asked.push_back(request);
        std::string why;
        if (request == "view pair sample") sampled = true;
        if (request == "view pair scene kept") {
            if (refuses) why = "no matching single-view route";
            else if (!sampled) why = "no valid sample for the original renderer profile";
            else requested = true;
        }
        const auto word = [](bool on) { return on ? "true" : "false"; };
        return std::string("{\"ok\": ") + word(why.empty()) + ", \"why\": \"" + why + "\", \"ended\": \"" + ended + "\", \"state\": \"" + (sampled ? "ready" : "idle") +
               "\", \"pulse\": {\"requested\": " + word(requested) + ", \"restoring\": " + word(restoring) + "}}";
    }
    std::string Follow(SceneLead& lead, SceneWay way) {
        asked.clear();
        return lead.Follow(way, std::string("{\"ok\": ") + (requested ? "true" : "false") + ", \"requested\": " + (requested ? "true}" : "false}"),
                           [this](const std::string& request) { return Answer(request); });
    }
};

void Ways() {
    for (const auto wanted : {SceneWay::Flat, SceneWay::Window, SceneWay::Around, SceneWay::Eyes}) {
        Check(ds2::WayOfScene(wanted, true) == wanted, "a scene is shown as the player chose");
        Check(ds2::WayOfScene(wanted, false) == SceneWay::Flat && ds2::WayOfScene(wanted, {}) == SceneWay::Flat, "and flat under a menu, and when nothing is known");
    }
    Check(ds2::WayOfScene(SceneWay::Eyes, true, true) == SceneWay::Window, "a question is read in the window, not through his eyes");
    Check(ds2::WayOfScene(SceneWay::Around, true, true) == SceneWay::Around && ds2::WayOfScene(SceneWay::Window, true, true) == SceneWay::Window &&
              ds2::WayOfScene(SceneWay::Flat, true, true) == SceneWay::Flat && ds2::WayOfScene(SceneWay::Around, false, true) == SceneWay::Flat,
          "one that asks for a button stays as he chose, around him too");
    Check(ds2::WayOfScene(SceneWay::Around, true, true, false, true) == SceneWay::Window && ds2::WayOfScene(SceneWay::Around, true, false, false, true) == SceneWay::Around &&
              ds2::WayOfScene(SceneWay::Flat, true, true, false, true) == SceneWay::Flat,
          "with the switch it goes from around him to the window for as long as it asks, and nowhere else");
    for (const auto wanted : {SceneWay::Window, SceneWay::Around, SceneWay::Eyes})
        Check(ds2::WayOfScene(wanted, true, true, true) == SceneWay::Flat && ds2::WayOfScene(wanted, true, false, true) == SceneWay::Flat,
              "an answer to choose that the strip cannot hold is read in the game's own picture");
}

// His file already holds a choice, so a build without the scenes in depth has to go over it: another standard would not reach him.
void WithoutDepth() {
    for (const auto& [file, chosen] : {std::pair{R"({"version": 4, "scene_way": 1})", SceneWay::Window}, {R"({"version": 4, "scene_way": 2})", SceneWay::Around},
                                       {R"({"version": 4, "scene_way": 0})", SceneWay::Window}, {R"({"version": 4, "scene_way": 3})", SceneWay::Window}, {"{}", SceneWay::Window}}) {
        const auto fit = core::Fit::FromJson(file);
        Check(fit && ds2::WayOfScene(*fit, true, false, true) == chosen, "a scene is shown as his file says, and in the window when it says nothing, or names a way that he can choose no more");
        Check(ds2::WayOfScene(*fit, true, true, true) == chosen, "and one that asks for a button changes nothing about it");
        Check(ds2::WayOfScene(*fit, true, false, false) == SceneWay::Flat, "without the scenes in depth each is flat, whatever his file says");
        Check(ds2::WayOfScene(*fit, true, false) == (core::kScenesInDepth ? chosen : SceneWay::Flat), "and this build goes by its own word");
        Check(ds2::WayOfScene(*fit, false, false, true) == SceneWay::Flat, "under a menu it is flat either way");
    }
}

void Asks() {
    ds2::SceneAsk ask;
    std::uint64_t now = 1000;
    bool asks = false;
    const auto frames = [&](bool prompt, std::uint64_t ms) {
        bool any = false;
        for (const auto end = now + ms; now < end; now += 11) any |= asks = ask.Follow(prompt, now);
        return any;
    };
    Check(!frames(false, 500) && !frames(true, 1600) && !frames(false, 5000), "the hint of how to leave the scene is no question");
    Check(frames(true, 4000) && asks, "a prompt that stays is one");
    Check(frames(false, 200) && frames(true, 100) && frames(false, 2800) && asks, "it stays a while, over a gap between two prompts too");
    frames(false, 400);
    Check(!asks, "and then the scene is all around him again");
    Check(!frames(true, 1600), "a new one begins from the start");
    ask = ds2::SceneAsk(ds2::SceneAsk::kWideMs), now += 5000;
    Check(!frames(true, 900) && frames(true, 200), "words that are cut off wait a second, for he cannot read them");
}

// In pixels of the strip that holds the game's prompts, 1966 of an interface 4096 wide.
void Strip() {
    constexpr std::uint32_t kStrip = 1966;
    Check(!ds2::CutOff({}, kStrip), "nothing is not cut off");
    Check(!ds2::CutOff({102, 200, 1131, 74}, kStrip) && !ds2::CutOff({72, 0, 1894 - 72, 368}, kStrip), "one of the game's own prompts is whole, and so are five of them");
    Check(ds2::CutOff({0, 0, 888, 368}, kStrip), "the answers of 26 December go on past its left end");
    Check(ds2::CutOff({900, 0, kStrip - 900, 368}, kStrip) && ds2::CutOff({0, 0, kStrip, 368}, kStrip), "and others past its right end, or both");
}

void Reading() {
    using ds2::FullScene;
    for (const bool icon : {true, false}) {
        ds2::ScenePrompts prompts;
        ds2::ScenePrompts::Frame frame{.front = SceneFront::Live, .sample = icon ? 1u : 0u};
        const auto run = [&](std::uint64_t now) { return prompts.Follow(frame, now); };
        for (unsigned t = 1000; t < 5000; t += 10)
            Check(run(t).full == FullScene::No, "a compact action or an empty strip alone preserves depth");
        frame.ear = true;
        for (unsigned t = 5000; t < 5250; t += 10)
            Check(run(t).full == FullScene::No, "a passing hand does not take over the scene");
        frame.ear = false;
        run(5250);
        frame.ear = true;
        for (unsigned t = 5300; t < 5600; t += 10)
            Check(run(t).full == FullScene::No, "a second visit needs its own continuous hold");
        const auto asked = run(5600);
        Check(asked.full == FullScene::Ear && asked.overlay, "the D-pad hand requests the full scene even when every label missed the strip");
        frame.native = true;
        for (unsigned t = 5700; t <= 11000; t += 100) {
            const auto shown = run(t);
            Check(shown.full == FullScene::Ear && !shown.overlay, "the native screen alone carries all the labels while reading");
        }
        frame.ear = false;
        Check(run(13999).full == FullScene::Ear, "there is time to lower the hand and read");
        const auto returning = run(14000);
        Check(returning.full == FullScene::No && !returning.overlay, "no stray crop over the last native frame when depth is requested");
        frame.native = false;
        Check(run(14011).overlay, "the stereo window and the surrounding view both need their HUD layers again");
    }
    ds2::ScenePrompts prompts;
    ds2::ScenePrompts::Frame frame{.front = SceneFront::Live, .sample = 1, .cut = true};
    for (unsigned t = 0; t < 5000; t += 10) {
        const auto stale = prompts.Follow(frame, t);
        Check(stale.full == FullScene::No && !stale.asks, "a single old strip held through a hitch cannot change the player's view");
    }
    prompts = ds2::ScenePrompts{};
    for (unsigned t = 0; t < 1000; t += 10) {
        if (t % 100 == 0) ++frame.sample;
        Check(prompts.Follow(frame, t).full == FullScene::No, "a brief cut stays in depth");
    }
    ++frame.sample;
    Check(prompts.Follow(frame, 1000).full == FullScene::Crop, "a sustained edge reaches the native frame after one second");
    auto held = prompts;
    frame.native = true;
    for (unsigned t = 1010; t < 4000; t += 10)
        Check(held.Follow(frame, t).full == FullScene::Crop, "the player still has time to read when the game stops drawing");
    Check(held.Follow(frame, 4000).full == FullScene::No, "a repeated copy cannot keep the full picture open indefinitely");
    frame.front = SceneFront::Covered;
    frame.ear = frame.native = true;
    for (unsigned t = 1010; t < 6000; t += 10) {
        const auto result = prompts.Follow(frame, t);
        Check(!result.asks && result.full == FullScene::No && result.overlay, "exploration and menus own their controls and their own layers");
    }
    frame.front = SceneFront::Live;
    Check(prompts.Follow(frame, 6000).full == FullScene::No, "a new scene inherits no old request");
}

void SideLabels() {
    using ds2::FullScene;
    for (const auto wanted : {SceneWay::Window, SceneWay::Around}) {
        ds2::ScenePrompts prompts;
        ds2::ScenePrompts::Frame f{.front = SceneFront::Live, .sample = 7, .labels = true};
        const auto read = [&](unsigned t) { return prompts.Follow(f, t); };
        for (unsigned t = 0; t < 2000; t += 10)
            Check(read(t).full == FullScene::No, "one old HUD sample seen by many headset frames is not evidence of a choice");
        ++f.sample;
        Check(read(2000).full == FullScene::No, "a fresh sample starts a new observation");
        f.labels = false;
        ++f.sample;
        read(2100);
        f.labels = true;
        ++f.sample;
        Check(read(2200).full == FullScene::No, "a disappearing label cancels an unfinished observation");
        ++f.sample;
        Check(read(2300).full == FullScene::No, "a short flash of aligned text stays in depth");
        ++f.sample;
        const auto next = read(2400);
        Check(next.full == FullScene::Labels && next.overlay && ds2::WayOfScene(wanted, true, next.asks, next.full != FullScene::No) == SceneWay::Flat,
              "sustained labels on both sides request the complete game picture before input");
        f.native = true;
        for (unsigned t = 2410; t < 5400; t += 10) {
            const auto shown = read(t);
            Check(shown.full == FullScene::Labels && !shown.overlay, "do not draw the button again over the native image");
        }
        const auto back = read(5400);
        Check(back.full == FullScene::No && !back.overlay && ds2::WayOfScene(wanted, true, back.asks, back.full != FullScene::No) == wanted,
              "a stale sample cannot keep the scene flat, even with a compact action on screen");
        f.native = false;
        f.sample = 0;
        for (unsigned t = 5410; t < 9000; t += 50) {
            Check(read(t).full == FullScene::No, "no change from a box with no prompt to show");
        }
    }
}

void FilmTitles() {
    ds2::ScenePrompts prompts;
    ds2::ScenePrompts::Frame frame{.front = SceneFront::Film, .sample = 1, .cut = true, .ear = true, .labels = true};
    Check(prompts.Follow(frame, 0).overlay, "keep the last stereo frame complete before the film arrives");
    frame.native = true;
    for (unsigned t = 10; t < 6000; t += 10) {
        frame.sample = t;
        const auto shown = prompts.Follow(frame, t);
        Check(!shown.overlay && !shown.asks && shown.full == ds2::FullScene::No, "film titles draw once and never change the scene mode");
    }
    for (const auto front : {SceneFront::Covered, SceneFront::Unknown, SceneFront::Room}) {
        frame.front = front;
        Check(prompts.Follow(frame, 6000).overlay, "leave the native menu and room controls alone");
    }
    ds2::SettleScene(SceneWay::Flat, SceneFront::Film);
    Check(!ds2::SceneIsClear() && !ds2::SceneHasButton(false), "film detection does not acquire menu input");
    ds2::ForgetScene();
}

// A press that begins while the answers stand on the flat screen (R41-35 of the review of 26 December 2026): one Start for the game, and never
// the mod's panel. The page of the game that lies over a scene is seen as flat, and there a held press is the panel's as ever.
void Button() {
    const auto press = [](std::uint64_t ms) {
        core::MenuPress button;
        std::pair<int, int> made;  // for the game and for the panel
        for (std::uint64_t now = 1000, before = 0; now < 7000; now += 10) {
            const auto out = button.Follow(now >= 1500 && now < 1500 + ms, false, "[]", now, {.scene = ds2::SceneHasButton(false)});
            made.first += out.game_down && !before, made.second += out.panel;
            before = out.game_down;
        }
        return made;
    };
    ds2::SettleScene(ds2::WayOfScene(SceneWay::Window, true, true, true), SceneFront::Live);
    Check(ds2::WantedScene() == SceneWay::Flat && ds2::SceneIsClear(), "an answer to choose is a scene that is shown flat");
    Check(press(130) == std::pair(1, 0) && press(2000) == std::pair(1, 0), "and the menu button is the game's in it, pressed once, short or held");
    Check(!ds2::SceneHasButton(true), "but not in the world");
    ds2::SettleScene(ds2::WayOfScene(SceneWay::Window, false), SceneFront::Covered);
    Check(ds2::WantedScene() == SceneWay::Flat && press(2000) == std::pair(0, 1), "over a menu of the game a held one is the panel's");
    ds2::SettleScene(SceneWay::Flat, SceneFront::Room);
    Check(!ds2::SceneIsClear() && press(130) == std::pair(1, 0) && press(2000) == std::pair(1, 0), "a scene of his room has the button too, once, for a repeat would end its pause");
    ds2::SettleScene(SceneWay::Window, SceneFront::Live);
    ds2::ForgetScene();
    Check(!ds2::SceneHasButton(false), "and nothing of a scene is left after it");
}

// The card that a scene has no pause.
void NoPause() {
    const core::EyePair eyes{{{}, {-.03f, 1.6f, 0}}, {{}, {.03f, 1.6f, 0}}};
    const auto card = [&](std::uint64_t now, bool may = true, bool exploring = false) { return ds2::NoPauseCard(may, exploring, 5000, eyes, now); };
    ds2::SettleScene(SceneWay::Around, SceneFront::Live);
    const auto shown = card(5100);
    Check(shown && shown->pose.position.y > 1.6f + shown->height && shown->pose.position.z < -1, "it stands before him, over the middle, clear of the words below");
    Check(card(7000) && !card(7001), "for two seconds");
    Check(!ds2::NoPauseCard(true, false, 0, eyes, 5100) && !card(5100, false) && !card(5100, true, true), "not without a refused press, with nothing to draw it on, or in the world");
    ds2::NoteSceneAsks(true, ds2::FullScene::Crop);
    Check(!card(5100), "an answer to choose stands alone");
    ds2::NoteSceneAsks(false, ds2::FullScene::No);
    ds2::SettleScene(SceneWay::Flat, SceneFront::Covered);
    Check(!card(5100), "and a menu of the game over the scene takes it away");
    ds2::SettleScene(SceneWay::Flat, SceneFront::Room);
    Check(card(5100).has_value(), "a scene of his room has it too");
    ds2::ForgetScene();
}

void Lead() {
    SceneLead lead;
    Game game;
    Check(game.Follow(lead, SceneWay::Flat).empty() && game.asked.empty(), "without a scene nothing is asked");
    game.Follow(lead, SceneWay::Around);
    Check(game.asked == std::vector<std::string>{"view pair", "view pair sample"}, "a sample first");
    game.Follow(lead, SceneWay::Around);
    Check(game.requested && game.asked.back() == "view pair scene kept", "and then the pairs");
    game.Follow(lead, SceneWay::Window);
    Check(game.asked.empty(), "a run that is kept needs no more questions");
    game.requested = false, game.restoring = true;
    game.Follow(lead, SceneWay::Around);
    Check(game.asked == std::vector<std::string>{"view pair"}, "the renderer gets back to the game's own picture first");
}

void Ends() {
    SceneLead lead;
    Game game;
    game.sampled = true;
    game.ended = "lease #2 idle; pair #1 the eye builders stalled; lens first sample";
    game.refuses = true;
    game.Follow(lead, SceneWay::Around);
    Check(!lead.FellBack(), "a previous pair and an unaccepted new request cannot fail the scene");
    game.refuses = false;
    game.Follow(lead, SceneWay::Around);
    Check(game.requested, "the game's scene starts with both eyes as chosen");
    game.requested = false;
    game.ended = "lease #3 idle; pair #1 the eye builders stalled; lens second sample";
    game.Follow(lead, SceneWay::Around);
    Check(game.requested && !lead.FellBack(), "extra details do not turn a previous pair into a new failure");
    game.requested = false;
    game.ended = "lease #3 idle; pair #2 " + std::string(ds2::kSceneOver);
    game.Follow(lead, SceneWay::Around);
    Check(!lead.FellBack(), "a scene that is over is no fault");
    game.requested = false;
    game.ended = "lease #3 idle; pair #3 the native eye builders rejected the pair";
    game.Follow(lead, SceneWay::Around);
    Check(lead.FellBack() && game.asked == std::vector<std::string>{"view pair", "view pair off"}, "one failed scene pair hands the scene to its native screen");
    Check(!lead.ShowedFlat(0) && !lead.ShowedFlat(30) && !lead.ShowedFlat(30), "a missing or repeated picture does not prove the screen is advancing");
    Check(lead.ShowedFlat(31) && !lead.ShowedFlat(32), "two distinct native pictures confirm one recovery");
    for (const auto way : {SceneWay::Around, SceneWay::Flat, SceneWay::Window, SceneWay::Eyes}) {
        Check(game.Follow(lead, way).empty() && game.asked.empty() && lead.FellBack(), "no new stereo attempt during the failed scene or its menu");
    }
    lead.Leave();
    Check(!lead.FellBack() && !lead.ShowedFlat(40), "exploration ends the fallback");
    game.Follow(lead, SceneWay::Window);
    Check(game.requested && !lead.FellBack(), "the next scene can draw stereo again");
}

// A brief window can close before the next 50 ms report. The renderer goes flat on its own,
// even while a menu hides the reason that the pair ended from the headset.
void BriefWindow() {
    using ds2::Drawn;
    using ds2::DrawnEyes;
    for (const bool failed : {false, true}) {
        Game game;
        SceneLead lead;
        DrawnEyes eyes;
        game.sampled = true;
        game.Follow(lead, SceneWay::Window);
        Check(game.requested, "the brief window was accepted");
        constexpr std::uint64_t start = 1000, cut = start + 38;
        eyes.Drew(true, start, true);
        Check(eyes.Showing(cut - 1) == Drawn::Changing, "the short window has not settled");
        game.requested = false;
        game.ended = failed ? "pair #1 the native eye builders rejected the pair" : "pair #1 " + std::string(ds2::kSceneOver);
        eyes.Drew(false, cut);
        game.Follow(lead, SceneWay::Flat);
        Check(game.asked.empty() && !lead.FellBack(), "the menu waits without attempting another pair");
        Check(!eyes.OnScreen() && eyes.Showing(cut + DrawnEyes::kLagMs - 1) == Drawn::Changing,
              "do not publish a leftover window pair as a native frame");
        eyes.Drew(false, cut + DrawnEyes::kLagMs);
        Check(eyes.Showing(cut + DrawnEyes::kLagMs) == Drawn::Flat, "the native picture settles independently of the headset poll");
        game.Follow(lead, SceneWay::Window);
        if (failed) {
            Check(lead.FellBack() && !game.requested && game.asked == std::vector<std::string>{"view pair", "view pair off"},
                  "the delayed error belongs to this window and prevents a second attempt");
            Check(!lead.ShowedFlat(51) && !lead.ShowedFlat(51) && lead.ShowedFlat(52), "a repeated native frame alone does not prove progress");
        } else {
            Check(!lead.FellBack() && game.requested, "a normal cut allows the next window");
        }
        lead.Leave();
        Check(!lead.FellBack() && !lead.ShowedFlat(53), "exploration never inherits the window's counters");
    }
}

void Heads() {
    Check(!ds2::LastSceneHead(), "no head before the session sends one");
    ds2::PublishSceneHead({7, {{0, 0, 0, 1}, {.1f, .2f, .3f}}});
    const auto head = ds2::LastSceneHead();
    Check(head && head->serial == 7 && head->pose.position.y == .2f, "the last one it sent");
    // A turning head, while made pictures come in between: the headset is told of the eyes 10 degrees ahead, so those are drawn.
    constexpr float kHalf = 5 * .01745329252f;
    xr::StereoFrame frame{};
    frame.view_serial = 8;
    for (const auto eye : {0, 1}) frame.views[eye].pose = {{0, 0, 0, 1}, {eye ? .03f : -.03f, 1.7f, 0}};
    const core::Pose screen{{0, 0, 0, 1}, {0, 1.7f, -core::kScreenAway}};
    Check(std::abs(ds2::HeadOfScene(frame, screen).pose.orientation.y) < 1e-5f, "the head of now, when nothing looks ahead");
    auto& ahead = frame.ahead.emplace();
    for (const auto eye : {0, 1}) {
        const float side = eye ? .03f : -.03f;
        ahead[eye] = {{0, std::sin(kHalf), 0, std::cos(kHalf)}, {side * std::cos(2 * kHalf), 1.7f, -side * std::sin(2 * kHalf)}};
    }
    const auto seen = ds2::HeadOfScene(frame, screen);
    Check(seen.serial == 8 && std::abs(seen.pose.orientation.y - std::sin(kHalf)) < 1e-4f && core::Length(seen.pose.position) < 1e-4f,
          "a scene is drawn with the very head that the headset is told of");
    ds2::ForgetScene();
    Check(!ds2::LastSceneHead() && ds2::WantedScene() == SceneWay::Flat, "and nothing after it");
}

}  // namespace

int main() {
    Ways();
    WithoutDepth();
    Asks();
    Strip();
    Reading();
    SideLabels();
    FilmTitles();
    Button();
    NoPause();
    Lead();
    Ends();
    BriefWindow();
    Heads();
    std::puts("scene show: all passed");
}
