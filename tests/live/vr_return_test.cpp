// Whole sequences on the way back from a flat screen, in the stand-in with the simulator and the fixture mod of vr_eyes_mod.cpp.
// Whatever came before, the session must end with both eyes up a short while after the game is playable and draws again.
//   menus    a scene at startup, refused and interrupted cameras, a change of route, quick menus and overlapping loads
//   own_scene  the two failed cameras and the mod's own frames after each return
//   stops    pictures that stop for half a second, two and twenty, with first person held and with both eyes up
//   layer    the short ones again with the frame-generation layer's module in the process
//   vr_return_test <stand-in> <mod> <case> <the layer's module>
#include <windows.h>

#include "vr_eyes_bench.h"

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
    const bool own = name == L"own_scene";
    Bench bench(argv[1], argv[2], 110, own);
    Player player(bench);
    if (own) player.Do("pictures every 2");
    if (name == L"layer") player.Do("layer load " + fs::path(argv[4]).string());
    if (own || name == L"menus") player.Do("scene window refused");
    player.Do("vr on");
    if (own || name == L"menus") SceneFailure(player, true, own);
    else player.Playing("the start");
    if (own) {
        SceneFailure(player, false, true);
    } else if (name == L"menus") {
        SceneFailure(player, false);
        Quick(player);
        Loads(player);
        Interruptions(player);
        Orders(player);
    } else if (name == L"stops") {
        Stops(player);
    } else if (name == L"layer") {
        Check(Has(bench.Status(), "\"frame_generation\": true"), "the session says the layer is loaded");
        Quick(player);
        Loads(player);
        StopOnTheWay(player, 2500);
    } else {
        Fail("no such case");
    }
    Check(Has(bench.game().Ask("vr off"), "\"state\": \"off\""), "VR stops when asked");
    Check(bench.game().Close() == 0, "the stand-in exits cleanly");
    return 0;
}
