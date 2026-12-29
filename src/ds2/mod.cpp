#include "ds2/mod.h"
#include "ds2/arm_probe.h"
#include "ds2/eye_post.h"
#include "ds2/balance_probe.h"
#include "ds2/care_action.h"
#include "ds2/far_mark.h"
#include "ds2/drink_action.h"
#include "ds2/eyes.h"
#include "ds2/extra_forward_probe.h"
#include "ds2/fist_contact.h"
#include "ds2/gun_aim.h"
#include "ds2/hand_magazine.h"
#include "ds2/hook_time.h"
#include "ds2/interface_probe.h"
#include "ds2/lens_drops.h"
#include "ds2/like_action.h"
#include "ds2/listener.h"
#include "ds2/marker_probe.h"
#include "ds2/menu_pointer.h"
#include "ds2/menu_state.h"
#include "ds2/near_people.h"
#include "ds2/one_eye.h"
#include "ds2/pcc_selection.h"
#include "ds2/picture_form.h"
#include "ds2/rain_haze.h"
#include "ds2/render_size.h"
#include "ds2/rumble.h"
#include "ds2/scene_pair.h"
#include "ds2/scanner_probe.h"
#include "ds2/shoulder_sensor.h"
#include "ds2/sign_action.h"
#include "ds2/subtitles.h"
#include "ds2/texture_room.h"
#include "ds2/thread_times.h"
#include "ds2/view_path.h"
#include "ds2/view_probe.h"
#include "ds2/vr.h"
#include "ds2/weapon_guard.h"
#include "ds2/world_probe.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string_view>

#include "decima/splash.h"

namespace ds2 {
namespace {

const live::Host* g_host = nullptr;

using Splash = decima::SplashMenu;
void* g_update = nullptr;
void (*g_last_logo)(Splash*) = nullptr;
std::atomic<bool> g_armed{};
const decima::SplashUI* const* g_ui = nullptr;
constexpr std::uintptr_t kSkipAvailable = 0, kSkipUsed = 1;
static_assert(alignof(Splash) > kSkipUsed);
// While the title callback runs, the skip state holds the address of its splash.
std::atomic<std::uintptr_t> g_skip{kSkipAvailable};
std::atomic_flag g_sampling{};
std::atomic<bool> g_monitor{};

const decima::MenuTransitions* Transitions() {
    const auto* ui = *g_ui;
    return ui && ui->menus ? ui->menus->controller : nullptr;
}

// The menu and Steam callbacks can run on different threads. Only sample from UI updates.
struct MenuSample {
    int mode, depth, top, opening, next, closing, out, entering, leaving, queued;
    bool operator==(const MenuSample&) const = default;
};

struct StartupTrace {
    ULONGLONG start = 0, deadline = 0;
    unsigned samples = 0;
    int phase = -1, allowed = -1, skipping = -1;
    bool saw_frame = false, done = false;
    MenuSample previous{};

    void Sample(const char* event, const decima::MenuTransitions* state, bool force = false) {
        if (done) return;
        const auto now = GetTickCount64();
        if (now >= deadline || samples >= 96) {
            done = true;
            g_monitor.store(false);
            g_host->log("startup ui: trace complete");
            return;
        }
        const MenuSample current = state
            ? MenuSample{state->mode, state->count, state->Top(), state->opening, state->Next(), state->closing,
                         state->Leaving(), state->entering, state->leaving, state->queued}
            : MenuSample{-1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
        if (!force && samples && previous == current) return;
        previous = current;
        ++samples;
        char line[256];
        std::snprintf(line, sizeof line,
                      "startup ui: %s ms=%llu phase=%d mode=%d depth=%d top=%d opening=%d next=%d "
                      "closing=%d out=%d entering=%d leaving=%d queued=%d allowed=%d skipping=%d",
                      event, now - start, phase, current.mode, current.depth, current.top, current.opening,
                      current.next, current.closing, current.out, current.entering, current.leaving, current.queued,
                      allowed, skipping);
        g_host->log(line);
    }
};
StartupTrace g_trace;

// Only the short observation is serialized. Never hold the flag across a native call.
void Observe(const char* event, const decima::MenuTransitions* state, const Splash* menu = nullptr,
             bool force = false) {
    if (g_sampling.test_and_set()) return;
    if (menu) {
        if (!g_trace.start) {
            g_trace.start = GetTickCount64();
            g_trace.deadline = g_trace.start + 45000;
            g_monitor.store(true);
        }
        force = menu->phase != g_trace.phase || menu->can_skip != g_trace.allowed || menu->skipping != g_trace.skipping;
        g_trace.allowed = menu->can_skip;
        g_trace.skipping = menu->skipping;
        g_trace.phase = menu->phase;
    } else if (std::string_view(event) == "frame") {
        force = !g_trace.saw_frame;
        g_trace.saw_frame = true;
    }
    if (std::string_view(event) == "skip") {
        g_trace.deadline = GetTickCount64() + 15000;
        g_trace.saw_frame = false;
    }
    g_trace.Sample(event, state, force);
    g_sampling.clear();
}

void OnMenus(live::Original<void(decima::MenuTransitions*, float)>& original,
             decima::MenuTransitions* controller, float seconds) {
    if (g_monitor.load() && controller && controller == Transitions()) Observe("frame", controller);
    original(controller, seconds);
    if (g_monitor.load() && controller && controller == Transitions()) Observe("updated", controller);
}

// The game can discard a title request while changing pages. It can also be idle before
// the first logo owns the page. Preserve the native update until both conditions clear.
void OnSplash(live::Original<void(Splash*, float)>& original, Splash* menu, float seconds) {
    if (g_skip.load() != kSkipAvailable || !menu || !menu->Matches(g_update)) {
        original(menu, seconds);
        return;
    }

    const auto* state = Transitions();
    Observe("splash", state, menu);
    if (menu->FirstLogo() && state && state->Ready() && state->Top() == decima::MenuTransitions::kSplash) {
        g_armed.store(true);
        seconds = menu->Shortened(seconds);
    }
    original(menu, seconds);
}

// Run the game's own last-logo event only at the native end of the first logo.
// The menu update above is not an event boundary and must not request the title.
void OnFirstFinish(live::Original<void(Splash*)>& original, Splash* menu) {
    const auto address = reinterpret_cast<std::uintptr_t>(menu);
    auto available = kSkipAvailable;
    if (g_skip.load() == kSkipAvailable && g_armed.load() && menu && menu->Matches(g_update) && menu->FirstLogo()) {
        const auto* state = Transitions();
        if (state && state->Ready() && state->Top() == decima::MenuTransitions::kSplash &&
            g_skip.compare_exchange_strong(available, address)) {
            Observe("skip", state, nullptr, true);
            g_last_logo(menu);
            // The callback can destroy the splash. Drop its address before observing the controller again.
            g_skip.store(kSkipUsed);
            const auto* next = Transitions();
            Observe("returned", next, nullptr, true);
            g_host->log(next && next->TitlePending() ? "startup logos: title request pending"
                                                    : "startup logos: title request not observed");
            return;
        }
    }
    if (!menu || g_skip.load() != address) original(menu);
}

// The game asks Steam for news over and over while it runs, so this marks its frames. Steam exports the function by
// name: no address of the game is needed. That it comes once per frame is still to be seen in the game (issue 9).
void OnSteamCallbacks(live::Original<void()>& original) {
    original();
    g_host->frame();
    SampleHeadContext();
    SampleVrContext();
    HoldEyePost();
    HoldTextureRoom();
}

bool Start(const live::Host& host, char* why, std::size_t size) {
    g_host = &host;
    const HMODULE steam = GetModuleHandleW(L"steam_api64.dll");
    void* callbacks = steam ? reinterpret_cast<void*>(GetProcAddress(steam, "SteamAPI_RunCallbacks")) : nullptr;
    if (!callbacks || !live::Hook<OnSteamCallbacks>::Set(host, callbacks)) {
        std::snprintf(why, size, "the game's frames cannot be followed");
        return false;
    }
    g_skip.store(kSkipAvailable);
    g_armed.store(false);
    g_monitor.store(false);
    g_sampling.clear();
    g_trace = {};
    g_ui = decima::SplashUI::Global(host.place("DSUISplashScreenMenuFunction title UI load"));
    g_update = host.place("DSUISplashScreenMenuFunction update");
    auto* first = host.place("DSUISplashScreenMenuFunction OnFinishSIELogo");
    g_last_logo = reinterpret_cast<void (*)(Splash*)>(host.place("DSUISplashScreenMenuFunction OnFinishDecimaLogo"));
    auto* controller = host.place("DSUIRootMenuController update");
    if (!g_ui || !g_update || !first || !g_last_logo || !controller ||
        !live::Hook<OnMenus>::Set(host, controller) || !live::Hook<OnFirstFinish>::Set(host, first) ||
        !live::Hook<OnSplash>::Set(host, g_update)) {
        host.log("startup logos: leaving the normal sequence in place");
    }
    StartViewProbe(host);
    StartRenderSize(host);
    StartInterfaceProbe(host);
    StartEyePost(host);
    StartTextureRoom(host);
    StartExtraForwardProbe(host);
    StartLensDrops(host);
    StartRainHaze(host);
    StartBalance(host);
    StartLikes(host);
    StartSigns(host);
    StartWeaponGuard(host);
    StartVr(host, SessionCommand);
    return true;
}

void Stop() {
    StopEyePost();  // first: whatever happens to the rest, the game gets its effects back
    StopTextureRoom();
    StopVr();
    StopRenderSize();
    StopPath();
    StopSigns();
    StopFists();
    StopArmProbe();
    StopViewProbe();
    StopInterfaceProbe();
    StopExtraForwardProbe();
    StopLensDrops();
}

bool Command(const char* request, char* answer, std::size_t size) {
    return VrCommand(request, answer, size) || TimeCommand(request, answer, size) || ThreadsCommand(request, answer, size) ||
           RumbleCommand(request, answer, size) ||
           ListenerCommand(*g_host, request, answer, size) || PathCommand(request, answer, size) ||
           NearPeopleCommand(request, answer, size) || BalanceCommand(request, answer, size) ||
           GunAimCommand(request, answer, size) || ScannerCommand(request, answer, size) ||
           MarkersCommand(request, answer, size) || SceneCommand(*g_host, request, answer, size) ||
           OdradekCommand(request, answer, size) || EffectsCommand(request, answer, size) ||
           RenderSizeCommand(request, answer, size) || InterfaceProbeCommand(request, answer, size) ||
           EyePostCommand(request, answer, size) || ExtraForwardCommand(request, answer, size) ||
           HudCommand(request, g_host->folder, answer, size) || SessionCommand(request, answer, size);
}

}  // namespace

// Requests that no line here takes go to the host, which knows none about guns: a new one of the hands needs its own line.
bool SessionCommand(const char* request, char* answer, std::size_t size) {
    if (std::string_view(request) == "gun project next") return PccCommand(request, answer, size);
    if (HandMagazineCommand(request, answer, size)) return true;
    if (FistCommand(*g_host, request, answer, size) || CareCommand(request, answer, size) || DrinkCommand(request, answer, size) ||
        FarMarkCommand(request, answer, size) || LikeCommand(request, answer, size) || SignCommand(request, answer, size) ||
        WorldProbeCommand(request, answer, size) || MenuPointerCommand(*g_host, request, answer, size)) return true;
    static std::mutex lock;
    const std::lock_guard guard(lock);
    return MenuStateCommand(request, g_ui, answer, size) || ArmProbeCommand(*g_host, request, answer, size) ||
           ViewProbeCommand(*g_host, request, answer, size);
}

const live::Mod& TheMod() {
    static constexpr live::Mod mod{&Start, &Stop, &Command};
    return mod;
}

}  // namespace ds2
