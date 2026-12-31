// Whole sequences on the way back from a flat screen, in the stand-in with the simulator and the fixture mod of vr_eyes_mod.cpp.
// Whatever came before, the session must end with both eyes up a short while after the game is playable and draws again.
//   menus    a scene at startup, refused and interrupted cameras, a change of route, quick menus and overlapping loads
//   room     a terminal closes, the head returns and the native screen keeps advancing without a stereo pair
//   diagnosis   stereo cannot start on a moving screen, then a fresh sample can start it
//   first_pair  the camera tracks the head while only native frames arrive, with no known refusal
//   first_retry  an accepted request never reaches the renderer until it is sampled again
//   own_scene  the two failed cameras and the mod's own frames after each return
//   choice_window, choice_around   reading a separated choice and asking for the full frame at either ear
//   credits   a film contains its own text, a menu still needs the separate prompt
//   fps_plain, fps_native, fps_external   the optional counter inside both eyes and the source of its numbers
//   stops    pictures that stop for half a second, two and twenty, with first person held and with both eyes up
//   layer    the short ones again with the frame-generation layer's module in the process
//   vr_return_test <stand-in> <mod> <case> <the layer's module>
#include <windows.h>

#include "vr_eyes_bench.h"
#include "core/pad_lease.h"
#include "../scene_choice_image.h"

using namespace livetest;

namespace {

// The stand-in's camera drops the first head it is given, and the session asks again two seconds later.
constexpr std::uint64_t kBackMs = 6000 * static_cast<std::uint64_t>(kPatience);

struct Player {
    explicit Player(Bench& bench) : bench(bench), game(bench.game()) {}

    void Do(const std::string& command) { Check(Has(game.Ask(command), "\"ok\": true"), command); }
    std::string Reason() { return core::JsonString(bench.Status(), "screen_reason"); }
    // Both eyes are up, and new pairs reach them.
    std::uint64_t Playing(const std::string& after, std::uint64_t limit = kBackMs) {
        const auto start = GetTickCount64();
        for (std::string status;;) {
            status = bench.Status();
            if (bench.Failed(status)) Fail(after + ": " + status);
            if (Has(status, "\"state\": \"eyes\"") && Has(status, "\"first_person\": true")) break;
            if (GetTickCount64() - start > limit) Fail("first person did not come back after " + after + ": " + status);
            Sleep(20);
        }
        const auto took = GetTickCount64() - start;
        const auto pairs = Number(bench.Status(), "pairs");
        game.Until("new pairs", [&] { return Number(bench.Status(), "pairs") > pairs + 5; });
        std::printf("%s: both eyes after %llu ms\n", after.c_str(), took);
        return took;
    }
    // For `ms` the session never lets first person go and never leaves both eyes.
    void Steady(std::uint64_t ms, const std::string& what) {
        for (const auto until = GetTickCount64() + ms; GetTickCount64() < until; Sleep(50)) {
            const auto status = bench.Status();
            if (!Has(status, "\"state\": \"eyes\"") || !Has(status, "\"first_person\": true")) Fail(what + ": " + status);
        }
    }
    void HeadLost(const char* what) {
        game.Until(what, [&] { return Has(bench.Status(), "\"first_person\": false"); });
    }
    void StopsOnTheScreen(const char* what) {
        Do("showing changing");
        game.Until(what, [&] { return Has(Reason(), "pictures had stopped"); });
    }
    void HeadOnTheScreen(const char* what) {
        game.Until(what, [&] {
            const auto status = bench.Status();
            return Has(status, "\"first_person\": true") && !Has(status, "pictures had stopped");
        });
    }

    Bench& bench;
    RunningGame& game;
};

void Quick(Player& player) {
    for (int menu = 0; menu < 10; ++menu) {
        player.Do("leave world");
        Sleep(30 + 45 * (menu % 5));
        player.Do("enter world");
        Sleep(20 + 60 * (menu % 4));
    }
    player.Playing("ten quick menus");
}

void Loads(Player& player) {
    player.Do("leave world");  // a menu, and a load begins under it
    Sleep(300);
    player.Do("pictures hold");
    Sleep(700);
    player.Do("enter world");  // the menu closes with the load still on
    Sleep(1000);
    player.Do("pictures go");
    player.Playing("a load over a menu");

    player.Do("pictures hold");  // a load, and a menu opens and closes over it
    Sleep(300);
    player.Do("leave world");
    Sleep(500);
    player.Do("enter world");
    Sleep(200);
    player.Do("leave world");
    Sleep(300);
    player.Do("pictures go");
    player.bench.WaitScreen();
    player.Do("enter world");
    player.Playing("a menu over a load");

    player.Do("leave world");  // a scene, the load after it, and play
    Sleep(1000);
    player.Do("pictures hold");
    Sleep(2500);
    player.Do("pictures go");
    Sleep(200);
    player.Do("enter world");
    player.Playing("a scene and a load");
}

void MorePictures(Player& player) {
    const auto before = player.bench.Status();
    player.game.Until("the game and the compositor to advance", [&] {
        const auto status = player.bench.Status();
        return Number(status, "pictures") > Number(before, "pictures") + 5 && Number(status, "frames") > Number(before, "frames") + 5;
    }, 4 * kPatience);
}

// A dark card with bright cyan lettering, in the top right of both composited eyes.
void CheckCounter(const Look& look) {
    Check(look.projection() && !look.uncovered(), "a separate counter above the eyes");
    for (const auto* eye : {&*look.left, &*look.right}) {
        // On this asymmetric headset, straight ahead is at 62% in the left image and 38% in the right.
        const auto ahead = eye->width() * (eye == &*look.left ? .62 : .38);
        unsigned dark = 0, ink = 0, first = eye->width(), last = 0, top = eye->height(), bottom = 0;
        for (UINT y = 0; y < eye->height() / 2; ++y) {
            for (UINT x = 0; x < eye->width(); ++x) {
                const auto p = eye->at(x, y);
                if (p.red >= 64 || p.green >= 64 || p.blue >= 64) continue;
                ++dark;
                first = std::min(first, x), last = std::max(last, x);
                top = std::min(top, y), bottom = std::max(bottom, y);
            }
        }
        Check(dark > 0 && first > ahead + .05 * eye->width() && last < ahead + .25 * eye->width() &&
              top > .38 * eye->height() && bottom < .47 * eye->height(),
              "the counter stays clear of the aim and away from the outer corner in each eye");
        const auto area = (last - first + 1) * (bottom - top + 1);
        const auto view = eye->width() * eye->height();
        Check(area > .002 * view && area < .004 * view && dark > .65 * area,
              "the dark card occupies about 0.3% of each simulated eye regardless of the digits shown");
        for (UINT y = top; y <= bottom; ++y) for (UINT x = first; x <= last; ++x) ink += Near(eye->at(x, y), 90, 210, 240, 38);
        Check(ink > 4, "the counter has visible captions");
    }
}

void FrameCounter(Player& player, bool native, bool external) {
    auto& bench = player.bench;
    const auto start = bench.Status();
    Check(Has(start, "\"fps_overlay_frames\": 0") && Has(start, "\"fps_original\": null") &&
          Has(start, "\"fps_pair_peak_ms\": null"), "off until requested");
    Check(Shot(bench, "fps-off").uncovered(), "no counter at first");
    if (native) player.Do("motion on");
    player.Do("panel set ui_language 0");
    player.Do("panel set fps_overlay 1");
    player.game.Until("rates from the running session", [&] {
        const auto s = bench.Status();
        if (bench.Failed(s)) Fail(s);
        if (Number(s, "fps_overlay_frames") < 5 || Has(s, "\"fps_original\": null") || !Number(s, "fps_original")) return false;
        if (Has(s, "\"fps_submitted\": null") || !Number(s, "fps_submitted")) return false;
        if (Has(s, "\"fps_pair_peak_ms\": null") || !Number(s, "fps_pair_peak_ms") || Number(s, "fps_pair_peak_ms") > 10000) return false;
        if (external) return Has(s, "\"fps_generated\": null") && Has(s, "\"frame_generation\": true");
        return !Has(s, "\"fps_generated\": null") && (Number(s, "fps_generated") > 0) == native &&
               Number(s, "fps_generated") <= Number(s, "fps_submitted");
    });
    CheckCounter(Shot(bench, "fps-en"));
    player.Do("panel set ui_language 1");
    bench.Sim("head pose 0 1.7 0 18 0 0");
    MorePictures(player);
    CheckCounter(Shot(bench, "fps-pt"));
    if (native) {
        // The configured multiplier stays the same while the generator loses and regains its inputs.
        player.Do("motion off");
        player.game.Until("fresh generations to fall to zero", [&] {
            const auto s = bench.Status();
            return Has(s, "\"fps_generated\": 0") && Number(s, "fps_original") > 0 && Number(s, "fps_submitted") > 0;
        });
        CheckCounter(Shot(bench, "fps-no-motion"));
        player.Do("motion on");
        player.game.Until("new generations to be counted again", [&] {
            const auto s = bench.Status();
            return !Has(s, "\"fps_generated\": null") && Number(s, "fps_generated") > 0;
        });
    }
    player.Do("leave world");
    bench.WaitScreen();
    MorePictures(player);
    const auto hidden = bench.Status();
    Check(Has(hidden, "\"fps_original\": null") && Has(hidden, "\"fps_generated\": null") && Has(hidden, "\"fps_submitted\": null") &&
          Has(hidden, "\"fps_pair_peak_ms\": null"),
          "no stale values in a menu");
    const auto before = Number(hidden, "fps_overlay_frames");
    MorePictures(player);
    Check(Number(bench.Status(), "fps_overlay_frames") == before, "the menu has the whole view");
    player.Do("enter world");
    player.Playing("the menu with the counter on");
    player.game.Until("the counter to return", [&] { return Number(bench.Status(), "fps_overlay_frames") > before; });
    CheckCounter(Shot(bench, "fps-back"));
    player.Do("panel set fps_overlay 0");
    MorePictures(player);
    Check(Shot(bench, "fps-clear").uncovered() && Has(bench.Status(), "\"fps_original\": null"), "no card after switching off");
    Check(Number(bench.Status(), "xr_failures") == 0, "the counter did not cost a frame");
}

// A pair on the screen has one quad per eye. Neither eye sees the entire native picture.
unsigned CheckWindow(const Look& look, double row) {
    Check(!look.projection() && Has(look.record, "\"type\": \"quad\"") && Number(look.record, "layerCount") == 2,
          "the scene window has two quads");
    const Screen left(*look.left), right(*look.right);
    Check(left.bounded() && right.bounded(), "both eyes see a bounded scene window");
    const auto l = left.at(0.1, row), r = right.at(0.9, row);
    Check(FirstColour(l) && r.blue >= 250 && LeftFrame(l) != 0 && LeftFrame(l) == RightFrame(r) &&
          Near(l, left.at(0.9, row)) && Near(r, right.at(0.1, row)), "each eye sees its own half of one scene frame");
    return LeftFrame(l);
}

// Look for each group's strokes at their own positions. The gaps in the synthetic lettering survive different headset resolutions.
void CheckLabels(const Look& look) {
    using Image = fixture::SceneChoiceImage;
    Check(!look.projection() && Number(look.record, "layerCount") == 1, "a single native screen with no duplicate HUD layers");
    for (const auto* eye : {&*look.left, &*look.right}) {
        const Screen screen(*eye);
        Check(screen.bounded(), "the complete native picture lies inside the eye");
        const auto seen = [&](double x, double y, unsigned colour) {
            unsigned hits = 0;
            for (int i = -20; i <= 20; ++i)
                for (int j = -2; j <= 2; ++j)
                    hits += Near(screen.at(x + .0015 * i, y + .0025 * j), colour & 255, (colour >> 8) & 255, (colour >> 16) & 255, 24);
            return hits >= 8;
        };
        Check(seen(.5, .73, Image::kWhite), "the central D-pad is visible");
        Check(seen(.25, .73, Image::kLeft) && seen(.89, .73, Image::kRight), "both separated side labels are visible");
        Check(seen(.5, .73 - 84. / 720, Image::kUp) && seen(.5, .73 + 84. / 720, Image::kDown), "both vertical labels are visible");
    }
}

void Credits(Player& player) {
    auto& bench = player.bench;
    bench.WaitEyes();
    player.Do("panel set fps_overlay 1");
    MorePictures(player);
    player.Do("chart film");
    bench.WaitScreen();
    player.game.Until("the title in the HUD sample", [&] { return Number(bench.Status(), "prompt_width") > 50; });
    MorePictures(player);
    const auto film = Shot(bench, "film-title");
    Check(!film.projection() && Number(film.record, "layerCount") == 1 && Double(bench.Status(), "prompt_light") == 0,
          "a film carries its own title with no extra copy");
    for (const auto* eye : {&*film.left, &*film.right}) {
        const Screen screen(*eye);
        unsigned ink = 0;
        for (int x = 465; x <= 535; ++x) ink += Near(screen.at(x / 1000., .73), 224, 224, 224, 24);
        Check(ink > 8, "the title itself remains visible in each eye");
    }
    player.Do("chart menu");
    player.game.Until("the ordinary menu prompt", [&] { return Double(bench.Status(), "prompt_light") > .9; });
    MorePictures(player);
    const auto menu = Shot(bench, "film-menu");
    Check(!menu.projection() && Number(menu.record, "layerCount") == 2, "the menu can show its prompt as a separate layer");
    Check(Has(bench.Status(), "\"scene_read_frames\": 0"), "a film never counts as an answer");
    Check(Has(bench.Status(), "\"fps_overlay_frames\": 0"), "the optional counter stays out of the scene, film and menu");
    player.Do("enter world");
    player.Playing("the film and the menu");
    player.game.Until("the counter at the start of play", [&] { return Number(bench.Status(), "fps_overlay_frames") > 0; });
}

void Choices(Player& player, bool window) {
    auto& bench = player.bench;
    const std::string tag = window ? "win" : "around";
    std::uint64_t read_frames = 0;
    const auto in_depth = [&](unsigned expected, const std::string& name) {
        player.game.Until("the requested stereo mode", [&] {
            return Number(bench.Heard(), "scene_runs") >= expected && Has(bench.Status(), "\"scene_read\": \"none\"");
        }, 7 * kPatience);
        if (window) bench.WaitScreen();
        else bench.WaitEyes();
        MorePictures(player);
        const auto look = Shot(bench, tag + name);
        Check(core::JsonString(bench.Status(), "scene_read_shown") == "none", "the last complete view is in depth");
        if (window) CheckWindow(look, 0.6);
        else CheckPair(look, "the surrounding scene");
        return Array(look.record, "pose");
    };
    const auto whole = [&](const std::string& reason) {
        player.game.Until("full scene for " + reason, [&] {
            const auto status = bench.Status();
            return core::JsonString(status, "scene_read") == reason && Has(status, "\"state\": \"screen\"") &&
                   Double(status, "prompt_light") == 0;
        }, 5 * kPatience);
        MorePictures(player);
        const auto look = Shot(bench, tag + "-" + reason);
        CheckLabels(look);
        const auto status = bench.Status();
        Check(core::JsonString(status, "scene_read_shown") == reason && Number(status, "scene_read_frames") > read_frames,
              "the headset submitted new fully lit reading frames for this reason");
        read_frames = Number(status, "scene_read_frames");
        Check(!player.game.state().pad_buttons && !player.game.state().pad_axes, "the labels are complete before any input");
        return Array(look.record, "pose");
    };
    const auto original = in_depth(1, "-before");
    bench.Sim("input clear\nhand l grip pose -0.2 1.3 -0.4 0 0 0\nhand r grip pose 0.2 1.3 -0.4 0 0 0");
    bench.Sim(window ? "head pose 0 1.7 0 18 0 0" : "head pose 0 1.7 0 -18 0 0");
    player.Do("chart pad");
    player.game.Until("the button before its words", [&] { return Double(bench.Status(), "prompt_light") > .9; }, 4 * kPatience);
    MorePictures(player);
    Check(Number(bench.Status(), "scene_read_frames") == 0, "an isolated direction icon keeps the current view");
    player.Do("chart labels");
    const auto reading = whole("labels");
    Check(reading.size() == 3 && std::abs(reading[0]) > .7, "the screen moves to the initial turn");
    bench.Sim("head pose 0 1.7 0 0 0 0");
    MorePictures(player);
    const auto glance = Shot(bench, tag + "-glance");
    Check(Array(glance.record, "pose") == reading && Array(glance.record, "ypr").at(0) == 0, "a glance does not drag the reading screen");
    player.Do("chart blank");
    const auto back = in_depth(2, "-after-labels");
    if (window) Check(original.size() == 3 && back == original, "the choice leaves the original window where it stood");
    player.Do("chart pad");
    player.game.Until("an isolated button in the headset", [&] { return Double(bench.Status(), "prompt_light") > .9; }, 4 * kPatience);
    const auto button = Shot(bench, tag + "-pad");
    Check(button.projection() != window && Number(button.record, "layerCount") >= (window ? 3 : 2), "a single icon preserves depth");
    if (!window) {
        player.Do("chart hidden");
        player.game.Until("an empty HUD sample", [&] {
            const auto status = bench.Status();
            return Number(status, "prompt_width") == 0 && Double(status, "prompt_light") == 0;
        });
        MorePictures(player);
        CheckPair(Shot(bench, tag + "-hidden"), "the scene with no visible icon or labels");
    }
    bench.Sim(window ? "hand l grip pose -0.14 1.66 0.07 0 0 0" : "hand r grip pose 0.14 1.66 0.07 0 0 0");
    whole("ear");
    bench.Sim(window ? "stick l 0 1" : "stick r 0 1");
    player.game.Until("only D-pad up", [&] { return player.game.state().pad_buttons == core::kPadUp; });
    Check(!player.game.state().pad_axes, "no analog push behind the direction");
    bench.Sim(window ? "stick l 0 0" : "stick r 0 0");
    player.game.Until("centering the stick beside the ear", [&] { return !player.game.state().pad_buttons && !player.game.state().pad_axes; });
    MorePictures(player);
    Check(core::JsonString(bench.Status(), "scene_read_shown") == "ear", "the hand can stay up and read again without pressing");
    bench.Sim("input clear\nhand l grip pose -0.2 1.3 -0.4 0 0 0\nhand r grip pose 0.2 1.3 -0.4 0 0 0");
    player.game.Until("a neutral gamepad", [&] { return !player.game.state().pad_buttons && !player.game.state().pad_axes; });
    player.Do("chart blank");
    const auto after = in_depth(3, "-after-ear");
    if (window) Check(after == original, "the ear gesture leaves the original window in place too");
    Check(Number(bench.Status(), "scene_failed") == 0 && Number(bench.Status(), "xr_failures") == 0 &&
          Number(bench.Heard(), "scene_runs") == 3, "exactly two normal returns, without a camera failure");
    player.Do("enter world");
    player.Playing("reading the scene");
}

void RefusedAtStartup(Player& player, double row) {
    auto& bench = player.bench;
    player.game.Until("the camera to refuse before its first pair", [&] {
        return Number(bench.Heard(), "scene_refusals") >= 2 && Has(bench.Status(), "\"state\": \"screen\"");
    }, 6 * kPatience);
    const auto first = CheckScreen(Shot(bench, "refused-first"), "the scene at startup", row);
    MorePictures(player);
    const auto next = CheckScreen(Shot(bench, "refused-next"), "the scene with its camera still unavailable", row);
    const auto heard = bench.Heard(), status = bench.Status();
    Check(first != next && Number(heard, "scene_runs") == 0 && Number(heard, "scene_stops") == 0 &&
          Number(status, "scene_failed") == 0 && Number(status, "scene_flat") == 0 && Has(status, "\"first_person\": false"),
          "before acceptance both eyes get fresh whole pictures without stopping a pair: " + heard + status);
    std::printf("scene camera refused at startup: both eyes saw native frames %u and %u\n", first, next);
    player.Do("scene window ready");
}

// The previous sample still says ready. Only a new sample after the refusal permits a pair on the new route.
void ChangedRoute(Player& player, bool counted_halves) {
    player.Do("enter world changed");
    player.game.Until("a new sample or repeated attempts on the stale route", [&] {
        const auto heard = player.bench.Heard();
        return Number(heard, "route_resamples") || Number(heard, "route_refusals") >= 3;
    }, 6 * kPatience);
    const auto heard = player.bench.Heard();
    Check(!counted_halves && Number(heard, "route_refusals") == 1 && Number(heard, "route_resamples") == 1,
          std::string("window pairs counted as native: ") + (counted_halves ? "yes" : "no") +
          ", expected one refusal and one new sample on return: " + heard);
    std::printf("window pairs excluded from native frames, changed route sampled again after one refusal\n");
}

// A window first, then a scene all around. After each failure only the whole, advancing picture should count.
void SceneFailure(Player& player, bool window, bool own = false) {
    auto& bench = player.bench;
    // The moving block overwrites rows 420 through 559 of the 720-line pattern in lab/game.cpp.
    const double row = own ? 0.5 : 0.6;
    const auto run = Number(bench.Heard(), "scene_runs") + 1;
    const std::string tag = window ? "window" : "scene";
    if (window) RefusedAtStartup(player, row);
    else player.Do("scene around");
    player.game.Until("the scene camera to take over", [&] {
        return Number(bench.Heard(), "scene_runs") == run && Has(bench.Status(), "\"first_person\": false");
    }, 4 * kPatience);
    const char* counter = window ? "pairs" : "stereo_unique";
    const auto pairs = Number(bench.Status(), counter);
    player.game.Until("fresh pairs from the scene camera", [&] {
        return Number(bench.Status(), counter) > pairs + 5;
    }, 4 * kPatience);
    unsigned before_failure = 0;
    if (window) before_failure = CheckWindow(Shot(bench, "window-start"), row);
    else CheckPair(Shot(bench, "scene-around"), "the scene before the camera fails");

    player.Do("scene camera fails");
    bool counted_halves = false;
    if (window) {
        player.game.Until("the window camera to stop", [&] {
            return Number(bench.Status(), "scene_failed") == run && Number(bench.Heard(), "scene_stops") == run;
        }, 4 * kPatience);
        MorePictures(player);
        const auto queued = CheckWindow(Shot(bench, "window-queued"), row);
        Check(queued != before_failure, "earlier scene pairs still reach the window after the stop");
        counted_halves = Number(bench.Status(), "scene_flat") != run - 1;
        player.Do("scene native screen");
        MorePictures(player);
    }
    player.game.Until("the failed scene to reach the native screen", [&] {
        const auto status = bench.Status();
        return Has(status, "\"state\": \"screen\"") && Number(status, "scene_failed") == run && Number(status, "scene_flat") == run;
    }, 4 * kPatience);
    const auto first = CheckScreen(Shot(bench, tag + "-first"), "the failed scene", row);
    MorePictures(player);
    const auto next = CheckScreen(Shot(bench, tag + "-next"), "the scene continues", row);
    Check(first != next, "the screen advances after the scene pair failed");
    const auto heard = bench.Heard(), status = bench.Status();
    Check(Number(heard, "scene_runs") == run && Number(heard, "scene_stops") == run &&
          Number(status, "scene_failed") == run && Number(status, "scene_flat") == run && Has(status, "\"first_person\": false") &&
          Has(core::JsonString(status, "pair_ended"), "the native eye builders rejected the pair"),
          "the failed scene is handed back once and never retried: " + heard + status);
    if (own) Check(Has(status, "\"own_frames\": true") && Has(status, "\"frame_generation\": false") &&
                   Has(status, "\"xr_failures\": 0"), "the mod's queue stayed active on the native screen");
    std::printf("scene camera failed: both eyes saw native frames %u and %u\n", first, next);

    if (window) ChangedRoute(player, counted_halves);
    else player.Do("enter world");
    player.Playing("a failed scene camera");
    CheckPair(Shot(bench, tag + "-return"), "exploration after the failed scene");
    if (own) {
        player.Do("motion on");
        const auto before = bench.Status();
        player.game.Until("new generated frames in exploration after the failed camera", [&] {
            const auto now = bench.Status();
            if (bench.Failed(now)) Fail(now);
            return Has(now, "\"own_frames\": true") && Has(now, "\"first_person\": true") &&
                   Has(now, "\"state\": \"eyes\"") && Number(now, "pairs") > Number(before, "pairs") + 5 &&
                   Number(now, "own_made") > Number(before, "own_made") + 20;
        }, 8 * kPatience);
        Check(Has(bench.Status(), "\"xr_failures\": 0"), "generated frames resumed without losing the headset");
        player.Do("motion off");
    }
}

// First person goes for a moment. The log says who took it, and whether a menu came after it.
void Interruptions(Player& player) {
    const auto file = player.bench.lab().run / "ds2vr" / "ds2vr.log";
    const auto before = sim::ReadShared(file).size();
    const auto log = [&] { return sim::ReadShared(file).substr(before); };
    player.Do("camera taken");
    player.game.Until("the game to take the camera", [&] { return Has(log(), "interrupted in world, the game took the camera"); });
    player.Playing("a camera the game took for a moment");
    Check(Has(log(), "VR: no menu followed, first person was away for ") && !Has(log(), "menu or a scene followed"),
          "an interruption with no menu is told apart");
    player.Do("camera for menu");
    player.game.Until("the menu button to give it back", [&] { return Has(log(), "interrupted in world, given back for the menu button"); });
    Sleep(1550);  // the most a menu took to open after the press, in twelve openings of run S007
    player.Do("leave world");
    player.game.Until("the menu to be noted", [&] { return Has(log(), "VR: a menu or a scene followed "); });
    player.Do("enter world");
    player.Playing("a menu that opened late");

    // A press of the button that opens nothing, not even in the time that the game's own opening takes.
    player.Do("camera for menu");
    player.HeadLost("a tap that opens nothing");
    const auto tap = player.Playing("a tap that opens nothing");
    Check(tap < 3200, "a tap that opened no menu costs the wait for one: " + std::to_string(tap) + " ms");

    // The game draws no frame, so its camera answers only when the host gives up. The headset must not wait for that.
    player.Do("camera silent");
    player.Do("camera taken");
    std::uint64_t frames = Number(player.bench.Status(), "frames"), at = GetTickCount64(), longest = 0;
    for (const auto until = at + 1500; GetTickCount64() < until; Sleep(5)) {
        const auto now = Number(player.bench.Status(), "frames");
        if (now == frames) continue;
        longest = std::max<std::uint64_t>(longest, GetTickCount64() - at);
        frames = now, at = GetTickCount64();
    }
    std::printf("the longest time without a frame while the camera was silent: %llu ms\n", longest);
    Check(longest < 400, "the headset waits for a camera that does not answer: " + std::to_string(longest) + " ms");
    player.game.Until("the camera's silence in the log", [&] { return Has(log(), "interrupted in world, the camera did not answer"); });
    player.Do("camera answers");
    player.Playing("a camera that did not answer");
}

// What interrupts the player in any order: a head that is not seen, a camera taken again and again, and VR switched off while
// the camera has not said who took it.
void Orders(Player& player) {
    for (const unsigned ms : {300u, 3000u}) {
        player.bench.Sim("head valid off");
        Sleep(ms);
        player.bench.Sim("head valid on");
        player.Playing("a head not seen for " + std::to_string(ms) + " ms");
        player.Do("leave world");
        player.bench.Sim("head valid off");
        player.Do("enter world");
        Sleep(ms);
        player.bench.Sim("head valid on");
        player.Playing("a head not seen as the menu closed, for " + std::to_string(ms) + " ms");
    }
    for (int i = 0; i < 6; ++i) {
        player.Do(i % 2 ? "camera taken" : "camera for menu");
        Sleep(60 + 170 * i);
    }
    player.Playing("a camera taken six times");
    player.Do("camera silent");
    player.Do("camera taken");
    player.HeadLost("a silent camera");
    player.Do("leave world");
    Sleep(100);
    player.Do("enter world");
    player.Playing("a menu while the camera was silent");
    player.Do("camera taken");
    player.HeadLost("a silent camera, again");
    Check(Has(player.game.Ask("vr off"), "\"state\": \"off\""), "VR does not stop while the camera is silent");
    player.Do("camera answers");
    player.Do("vr on");
    player.Playing("VR off and on with the camera silent");
}

// The pictures stop as the menu closes, which is how the ship's menu froze.
void StopOnTheWay(Player& player, unsigned ms) {
    player.Do("leave world");
    player.bench.WaitScreen();
    player.Do("pictures hold");
    player.Do("enter world");
    Sleep(ms);
    player.Do("pictures go");
    player.Playing("pictures that stopped for " + std::to_string(ms) + " ms on the way back");
}

void Diagnosis(Player& player) {
    const auto file = player.bench.lab().run / "ds2vr" / "ds2vr.log";
    const std::string issue = "stereo issue start dynamic ";
    player.bench.WaitScreen();
    player.HeadOnTheScreen("first person while stereo is refused");
    MorePictures(player);
    player.game.Until("a diagnosis for the repeated refusals", [&] { return Has(sim::ReadShared(file), issue); }, 12 * kPatience);
    const auto before = sim::ReadShared(file);
    const auto at = before.find(issue);
    Check(at != std::string::npos && std::stoull(before.substr(at + issue.size())) >= 4000,
          "the warning waits for a sustained failure to start");
    Check(Has(player.bench.Status(), "\"state\": \"screen\"") && !Has(before, "stereo recovered") && !Has(before, "VR: showing stereo"),
          "a camera and fresh flat pictures are not stereo");
    player.Do("diagnosis clear");
    player.Playing("the renderer accepts a new stereo start");
    player.game.Until("the recovery to reach the brief log", [&] { return Has(sim::ReadShared(file), "stereo recovered"); });
    const auto after = sim::ReadShared(file);
    Check(after.find("stereo issue ") == at && after.rfind("stereo issue ") == at &&
          after.find("VR: showing stereo") < after.find("stereo recovered"), "one diagnosis followed by confirmed recovery");
}

// The stand-in accepts the request but keeps presenting flat pictures. Only change the presentation at the end.
void FirstPair(Player& player) {
    auto& bench = player.bench;
    const auto file = bench.lab().run / "ds2vr" / "ds2vr.log";
    bench.WaitScreen();
    player.HeadOnTheScreen("first person before the first pair");
    player.game.Until("a renewed pair request", [&] { return Number(bench.Heard(), "pair_renewals") > 0; });
    const auto first = CheckScreen(Shot(bench, "first-flat"), "before moving the head");
    bench.Sim("head pose 0.05 1.65 -0.1 20 0 0");
    player.game.Until("the camera to follow the headset on the flat screen", [&] {
        const auto head = Numbers(core::JsonString(bench.Heard(), "head"));
        return head.size() == 10 && std::abs(head[4]) > 0.1 && std::abs(head[9]) > 0.05;
    });
    const auto turned = Shot(bench, "turned-flat");
    Check(!turned.projection() && Has(turned.record, "\"type\": \"quad\"") && Number(turned.record, "layerCount") == 1,
          "the compositor still shows a single screen with the head turned");
    bench.Sim("head pose 0 1.7 0 0 0 0");
    MorePictures(player);
    Check(CheckScreen(Shot(bench, "still-flat"), "after moving the head") != first,
          "both eyes see the same advancing screen while the camera tracks");

    bench.Sim("btn menu press 250");
    player.game.Until("the panel on the flat picture", [&] { return Has(bench.Status(), "\"panel\": true"); });
    const auto renewals = Number(bench.Heard(), "pair_renewals");
    player.game.Until("pair requests to continue behind the panel", [&] { return Number(bench.Heard(), "pair_renewals") > renewals + 3; });
    const auto closing = GetTickCount64();
    player.Do("panel close");
    player.game.Until("the panel to close", [&] { return Has(bench.Status(), "\"panel\": false"); });
    player.game.Until("a diagnosis after closing the panel", [&] { return Has(sim::ReadShared(file), "stereo issue "); }, 15 * kPatience);
    const auto log = sim::ReadShared(file), status = bench.Status();
    const std::string issue = "stereo issue start waiting ";
    const auto at = log.find(issue);
    Check(at != std::string::npos && log.find("stereo issue ") == at && log.rfind("stereo issue ") == at &&
          !Has(log, "stereo recovered"), "one startup warning without blaming a graphics setting");
    Check(GetTickCount64() - closing >= 10000 && std::stoull(log.substr(at + issue.size())) >= 10000,
          "closing the panel starts a fresh ten-second wait");
    Check(Has(status, "\"first_person\": true") && Has(status, "\"state\": \"screen\"") && Number(status, "flat_or_fading") > 0 &&
          Number(status, "pairs") == 0 && Number(status, "stereo_unique") == 0 && Number(status, "stereo_reused") == 0,
          "a tracked camera and renewed request still produced zero stereo pairs");

    player.Do("showing pair");
    player.Playing("the first complete pair arrives");
    CheckPair(Shot(bench, "first-pair"), "the first stereo frames after a tracked flat start");
    player.game.Until("confirmed recovery", [&] { return Has(sim::ReadShared(file), "stereo recovered"); });
    Check(Number(bench.Status(), "stereo_unique") > 0, "fresh stereo projections reach the headset");
}

void FirstRetry(Player& player) {
    auto& bench = player.bench;
    bench.WaitScreen();
    player.HeadOnTheScreen("first person with a renderer that never begins");
    player.game.Until("a cold run to be kept", [&] { return Number(bench.Heard(), "pair_renewals") >= 2; });
    const auto before = Number(bench.Heard(), "sample_id");
    const auto flat = Shot(bench, "before-retry");
    Check(!flat.projection() && Number(bench.Status(), "pairs") == 0, "no synthetic pair stands in for a slow start");
    player.game.Until("one retry of the same cold run", [&] { return Number(bench.Heard(), "pair_retries") > 0; }, 16 * kPatience);
    player.Playing("a fresh sample starts stereo without opening a menu");
    CheckPair(Shot(bench, "retry-pair"), "both eyes show the first fresh pair");
    const auto log = sim::ReadShared(bench.lab().run / "ds2vr" / "ds2vr.log");
    const auto retry = log.find("stereo startup retry");
    Check(log.find("stereo startup tracked") < log.find("stereo startup requested") &&
          log.find("stereo startup requested") < retry && retry != std::string::npos && log.rfind("stereo startup retry") == retry,
          "the startup log separates tracking, a requested run and one retry");
    Check(Number(bench.Heard(), "sample_id") > before && Number(bench.Heard(), "pair_retries") == 1 &&
          Number(bench.Status(), "stereo_unique") > 0, "one retry, a new sample and a fresh stereo projection");
}

void RoomReturn(Player& player) {
    for (const std::string route : {"room clear", "room projection", "room head", "room delayed",
                                    "room missing", "room stale", "room expired", "room incompatible", "room builder"}) {
        player.Do("leave world");
        player.bench.WaitScreen();
        player.HeadLost("the terminal took first person");
        MorePictures(player);
        if (route == "room projection") {
            player.bench.Sim("btn menu press 1500");
            player.game.Until("the panel above the terminal", [&] { return Has(player.bench.Status(), "\"panel\": true"); });
            Sleep(1200);
            player.Do("panel close");
            player.game.Until("the panel closed", [&] { return Has(player.bench.Status(), "\"panel\": false"); });
            Check(Has(player.bench.Status(), "\"state\": \"screen\"") && Has(player.bench.Status(), "\"first_person\": false"),
                  "closing the panel leaves the terminal in control");
        }
        const auto before = player.bench.Heard();
        player.Do(route);
        if (route != "room clear") {
            player.HeadOnTheScreen("the room has a head again");
            MorePictures(player);
            Check(Has(player.bench.Status(), "\"state\": \"screen\""), "moving native screen before recovery");
        }
        if (route == "room missing" || route == "room stale" || route == "room expired" || route == "room incompatible") {
            player.game.Until("several sample requests during " + route, [&] {
                return Number(player.bench.Heard(), "trial_requests") > Number(before, "trial_requests") + 3;
            });
            Sleep(2700);  // longer than the two waits before a camera release
            MorePictures(player);
            const auto after = player.bench.Heard();
            const bool renewed = route == "room expired" || route == "room incompatible";
            const auto samples = Number(after, "room_samples") - Number(before, "room_samples");
            Check(renewed ? samples > 3 : samples == 0, "only accepted requests renew the trial during " + route);
            Check(Number(after, "room_releases") == Number(before, "room_releases") && Has(player.bench.Status(), "\"state\": \"screen\""),
                  "no release without new eligible builder refusals during " + route);
            continue;
        }
        if (route == "room builder") {
            player.game.Until("the builder to refuse distinct fresh samples", [&] {
                return Number(player.bench.Heard(), "builder_refusals") > Number(before, "builder_refusals") + 2;
            });
        }
        const auto stereo = Number(player.bench.Status(), "stereo_unique");
        player.Playing(route);
        player.Steady(300, route);
        Check(Number(player.bench.Status(), "stereo_unique") > stereo, "fresh stereo submissions reach the headset");
        const auto after = player.bench.Heard();
        const bool stuck = route == "room head" || route == "room delayed" || route == "room builder";
        Check(Number(after, "room_releases") - Number(before, "room_releases") == (stuck ? 1u : 0u),
              "only a persistent refusal needs a new camera: " + after);
        const auto samples = Number(after, "room_samples") - Number(before, "room_samples");
        Check(route == "room delayed" || route == "room builder" ? samples > 1 : samples == (route == "room clear" ? 0u : 1u),
              "only delayed or refused builds need multiple samples: " + after);
    }
    player.Do("leave world");
    player.bench.WaitScreen();
    player.HeadLost("the terminal took first person again");
    const auto before = player.bench.Heard();
    player.Do("diagnosis dynamic");
    player.Do("room clear");
    player.HeadOnTheScreen("a renderer setting still refuses stereo");
    player.game.Until("the renderer to reject several new samples", [&] {
        return Number(player.bench.Heard(), "room_samples") > Number(before, "room_samples") + 4;
    });
    Sleep(2700);
    Check(Number(player.bench.Heard(), "room_releases") == Number(before, "room_releases"),
          "a known renderer setting cannot be repaired by releasing the camera");
    player.Do("diagnosis clear");
    player.Playing("the renderer accepts stereo in the room again");
}

void Stops(Player& player) {
    for (const unsigned ms : {500u, 2000u, 20'000u}) StopOnTheWay(player, ms);

    // With both eyes up a game that stops is only a game that stops: nothing is let go.
    for (const unsigned ms : {500u, 2500u}) {
        player.Do("pictures hold");
        player.Steady(ms, "a pause in the pictures drops a healthy session");
        player.Do("pictures go");
        player.Steady(500, "the end of a pause drops a healthy session");
    }

    // The return itself stops them, three times in a row. The last wait is the longest, six seconds.
    player.Do("showing flat");
    player.bench.WaitScreen();
    player.StopsOnTheScreen("the first stop");
    for (const char* stop : {"the second stop", "the third stop"}) {
        player.Do("showing flat");
        player.HeadOnTheScreen("a new try");
        player.StopsOnTheScreen(stop);
    }
    player.Do("showing pair");
    Check(player.Playing("three stops in one return", 10'000) > 3000, "tries that keep freezing the screen do not spread");

    // Two of them make the next try wait three seconds. VR switched off and on meanwhile owes none of it.
    player.Do("showing flat");
    player.bench.WaitScreen();
    player.StopsOnTheScreen("the first stop");
    player.Do("showing flat");
    player.HeadOnTheScreen("the second try");
    player.StopsOnTheScreen("the second stop");
    Check(Has(player.game.Ask("vr off"), "\"state\": \"off\""), "VR stops when asked");
    player.Do("showing pair");
    player.Do("vr on");
    for (const auto until = GetTickCount64() + kBackMs; !Has(player.bench.Status(), "\"state\": \"eyes\"");) {
        if (Has(player.Reason(), "pictures had stopped")) Fail("VR that has just started pays for the stops before it");
        if (GetTickCount64() > until) Fail("VR switched off and on during a wait does not come back: " + player.bench.Status());
    }
    player.Playing("VR off and on during a wait");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    Check(argc == 5, "pass the stand-in, the mod, the case and the layer's module");
    sim::Ok(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM");
    const std::wstring name = argv[3];
    const bool room = name == L"room", own = name == L"own_scene";
    const bool native = name == L"fps_native", external = name == L"fps_external";
    const bool choices = name == L"choice_window" || name == L"choice_around";
    Bench bench(argv[1], argv[2], 110, own || native || room);
    Player player(bench);
    if (own || native || room) player.Do("pictures every 2");
    if (name == L"layer" || external) player.Do("layer load " + fs::path(argv[4]).string());
    if (own || name == L"menus") player.Do("scene window refused");
    if (choices) player.Do(name == L"choice_window" ? "chart window" : "chart around");
    if (name == L"credits") player.Do("chart around");
    if (name == L"diagnosis") player.Do("diagnosis dynamic");
    if (name == L"first_pair") player.Do("showing flat");
    if (name == L"first_retry") player.Do("first cold");
    player.Do("vr on");
    if (choices) Choices(player, name == L"choice_window");
    else if (name == L"credits") Credits(player);
    else if (own || name == L"menus") SceneFailure(player, true, own);
    else if (name != L"diagnosis" && name != L"first_pair" && name != L"first_retry") player.Playing("the start");
    if (own) {
        SceneFailure(player, false, true);
    } else if (native || external || name == L"fps_plain") {
        FrameCounter(player, native, external);
    } else if (name == L"menus") {
        SceneFailure(player, false);
        Quick(player);
        Loads(player);
        Interruptions(player);
        Orders(player);
    } else if (name == L"diagnosis") {
        Diagnosis(player);
    } else if (name == L"first_pair") {
        FirstPair(player);
    } else if (name == L"first_retry") {
        FirstRetry(player);
    } else if (room) {
        RoomReturn(player);
    } else if (name == L"stops") {
        Stops(player);
    } else if (name == L"layer") {
        Check(Has(bench.Status(), "\"frame_generation\": true"), "the session says the layer is loaded");
        Quick(player);
        Loads(player);
        StopOnTheWay(player, 2500);
    } else if (!choices && name != L"credits") {
        Fail("no such case");
    }
    Check(Has(bench.game().Ask("vr off"), "\"state\": \"off\""), "VR stops when asked");
    Check(bench.game().Close() == 0, "the stand-in exits cleanly");
    return 0;
}
