// Exercise the real mod against a native-style event sequence. No game files or desktop input.
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <optional>
#include <string>
#include <string_view>

#include "decima/splash.h"
#include "ds2/mod.h"

namespace {

using Menu = decima::SplashMenu;
using Controller = decima::MenuTransitions;
void (*tick)(Menu*, float) = nullptr;
void (*root_tick)(Controller*, float) = nullptr;
void (*finish)(Menu*) = nullptr;
std::atomic<std::int32_t> inside = 0;
Controller state{};
decima::MenuManager manager{{}, &state};
decima::SplashUI ui{&manager};
// RIP-relative load with a one-byte gap before the slot.
struct TitleLoad {
    std::uint8_t instruction[7]{0x48, 0x8b, 0x0d, 1};
    const decima::SplashUI* slot = &ui;
} title;
static_assert(offsetof(TitleLoad, slot) == 8);

std::string trace;
std::string_view missing;
bool accept_finish = true, accept_title = true;
std::optional<Menu> dismissible;
Menu* other_finish = nullptr;
int updates = 0, root_updates = 0, next_logos = 0, titles = 0;
float interval = 0;

void Check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

void Update(Menu* menu, float seconds) {
    ++updates;
    interval = seconds;
    menu->elapsed += seconds;
}
void RootUpdate(Controller*, float seconds) {
    Check(seconds == 0.125f, "the root controller keeps the original interval");
    ++root_updates;
}
void NextLogo(Menu*) { ++next_logos; }
void LastLogo(Menu* menu) {
    ++titles;
    Check(menu->phase == 3 && !menu->skipping, "no direct skip and no artificial phase changes");
    Check(!state.entering && !state.opening && !state.leaving && !state.closing && !state.queued, "idle controller");
    const int before = next_logos;
    finish(menu);  // reentry before the game records its pending state
    Check(next_logos == before, "suppress reentry for the active splash");
    if (other_finish) {
        finish(other_finish);
        Check(next_logos == before + 1, "forward a different splash while the title callback runs");
    }
    if (dismissible && menu == &*dismissible) dismissible.reset();
    if (!accept_title) return;
    state.opening = 1;
    state.pages[0] = Controller::kTitle;
}

void* Place(const char* name) {
    const std::string_view key = name;
    if (key == missing) return nullptr;
    if (key == "DSUISplashScreenMenuFunction update") return reinterpret_cast<void*>(&Update);
    if (key == "DSUIRootMenuController update") return reinterpret_cast<void*>(&RootUpdate);
    if (key == "DSUISplashScreenMenuFunction OnFinishSIELogo") return reinterpret_cast<void*>(&NextLogo);
    if (key == "DSUISplashScreenMenuFunction OnFinishDecimaLogo") return reinterpret_cast<void*>(&LastLogo);
    if (key == "DSUISplashScreenMenuFunction title UI load") return title.instruction;
    return nullptr;
}

bool Hook(void* target, void* detour, void** original) {
    *original = target;
    if (target == reinterpret_cast<void*>(&RootUpdate)) root_tick = reinterpret_cast<decltype(root_tick)>(detour);
    if (target == reinterpret_cast<void*>(&NextLogo)) {
        if (!accept_finish) return false;
        finish = reinterpret_cast<decltype(finish)>(detour);
    }
    if (target == reinterpret_cast<void*>(&Update)) tick = reinterpret_cast<decltype(tick)>(detour);
    return true;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    Check(argc == 2 && LoadLibraryW(argv[1]), "the stand-in Steam library loads");
    live::Host host{};
    host.inside = &inside;
    host.value = [](const char*, double initial) -> const std::atomic<double>* {  // the real host always has one
        static std::deque<std::atomic<double>> kept;
        return &kept.emplace_back(initial);
    };
    host.frame = [] {};
    host.log = [](const char* line) { trace += line; trace += '\n'; };
    host.place = Place;
    host.find = [](const char*, const char*) -> void* { return nullptr; };
    host.hook = Hook;
    host.guard = [](void (*body)(void*), void* data) { body(data); return true; };
    const auto& mod = ds2::TheMod();
    char why[256]{};
    Check(mod.start(host, why, sizeof why), "start");
    Check(root_tick && tick && finish, "observe the controller and use the first logo's actual completion");

    void* methods[Menu::kUpdateSlot + 1]{};
    Menu menu{};
    menu.methods = methods;
    menu.phase = 3;
    menu.can_skip = 1;
    menu.duration = 4.0f;
    const auto idle = [] {
        state = {};
        state.count = 1;
        state.stack[0].id = Controller::kSplash;
    };
    const auto unchanged = [&] {
        const int before = updates;
        menu.elapsed = 0;
        tick(&menu, 0.125f);
        Check(updates == before + 1 && interval == 0.125f && !titles, "preserve the native update");
    };
    idle();
    unchanged();
    methods[Menu::kUpdateSlot] = reinterpret_cast<void*>(&Update);
    for (const int phase : {0, 1, 2, 4, 5, 6, 7, 8, 9, 255}) {
        menu.phase = static_cast<std::uint8_t>(phase);
        unchanged();
    }
    Check(trace.find("phase=0 ") != std::string::npos, "observe setup");
    menu.phase = 3;
    for (const int allowed : {0, 2}) {
        menu.can_skip = static_cast<std::uint8_t>(allowed);
        unchanged();
        finish(&menu);
    }
    menu.can_skip = 1;
    menu.skipping = 1;
    unchanged();
    finish(&menu);
    menu.skipping = 0;
    state.entering = 5;
    unchanged();
    finish(&menu);
    Check(next_logos == 4 && !titles, "first viewing, existing skip and refusal retain the original chain");
    idle();
    state.opening = 1;
    unchanged();
    idle();
    state.leaving = 1;
    unchanged();
    idle();
    state.queued = 1;
    unchanged();
    idle();
    state.closing = 1;
    unchanged();
    idle();
    state.stack[0].id = Controller::kTitle;
    unchanged();
    state.count = 18;
    Check(state.Top() == -1, "an invalid count cannot index the stack");
    unchanged();
    idle();
    manager.controller = nullptr;
    unchanged();
    manager.controller = &state;
    ui.menus = nullptr;
    unchanged();
    ui.menus = &manager;
    title.slot = nullptr;
    unchanged();
    title.slot = &ui;

    menu.elapsed = 0;
    Menu* first = &dismissible.emplace(menu);
    const auto first_address = reinterpret_cast<std::uintptr_t>(first);
    tick(first, 0.125f);
    Check(first->elapsed == first->duration && !titles, "expire only the first logo and wait for its finish event");
    tick(first, 0.125f);
    Check(interval == 0.125f && !titles, "do not accelerate the dismissal animation");
    Menu second = menu;
    other_finish = &second;
    finish(first);
    other_finish = nullptr;
    Check(titles == 1 && inside == 0, "one final event replaces the first completion");
    Check(!dismissible, "the title request can destroy the splash");
    Check(trace.find("title request pending") != std::string::npos, "record the pending title");

    idle();
    tick(&second, 0.125f);
    finish(&second);
    Check(interval == 0.125f && titles == 1 && next_logos == 6, "a later splash keeps its native sequence");
    Menu& recycled = dismissible.emplace(menu);
    Check(reinterpret_cast<std::uintptr_t>(&recycled) == first_address, "reuse the dismissed splash's storage");
    tick(&recycled, 0.125f);
    finish(&recycled);
    Check(interval == 0.125f && titles == 1 && next_logos == 7, "a later splash can have the same address");
    dismissible.reset();
    idle();
    state.stack[0].id = Controller::kTitle;
    root_tick(&state, 0.125f);
    const auto length = trace.size();
    for (int i = 0; i < 120; ++i) root_tick(&state, 0.125f);
    Check(root_updates == 121 && trace.size() == length, "stable page, all ticks forwarded without repeated logging");
    state.count = 0;
    root_tick(&state, 0.125f);
    Check(trace.find("top=-1 ", length) != std::string::npos, "ignore stale IDs on an empty stack");
    mod.stop();

    idle();
    trace.clear();
    Check(mod.start(host, why, sizeof why), "reload");
    for (int i = 0; i < 120; ++i) {
        state.queued = static_cast<std::uint8_t>(i % 2);
        tick(&menu, 0.125f);
    }
    idle();
    Check(trace.find("trace complete") != std::string::npos, "end telemetry on a noisy controller");
    finish(&menu);
    Check(titles == 2, "the sample cap does not disable the feature");
    mod.stop();

    idle();
    trace.clear();
    accept_title = false;
    Check(mod.start(host, why, sizeof why), "reload for a refused title");
    menu.elapsed = 0;
    tick(&menu, 0.125f);
    finish(&menu);
    Check(titles == 3 && next_logos == 7 && !state.TitlePending(), "make one title attempt and suppress its reentry");
    Check(trace.find("title request not observed") != std::string::npos, "record the refusal");
    tick(&menu, 0.125f);
    finish(&menu);
    Check(interval == 0.125f && titles == 3 && next_logos == 8, "a late completion after refusal proceeds natively");
    mod.stop();

    for (auto key : {"DSUISplashScreenMenuFunction title UI load", "DSUISplashScreenMenuFunction OnFinishSIELogo",
                     "DSUISplashScreenMenuFunction OnFinishDecimaLogo", "DSUIRootMenuController update"}) {
        missing = key;
        tick = nullptr;
        Check(mod.start(host, why, sizeof why) && !tick, "no acceleration with a missing dependency");
        mod.stop();
    }
    missing = {};
    accept_finish = false;
    Check(mod.start(host, why, sizeof why) && !tick, "no acceleration if the completion hook fails");
    mod.stop();
    return 0;
}
