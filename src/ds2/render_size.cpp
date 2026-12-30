#include "ds2/render_size.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>

#include "core/json.h"
#include "decima/display_size.h"
#include "decima/dlss.h"
#include "decima/fsr_choice.h"
#include "ds2/find.h"

namespace ds2 {

unsigned SessionBlocks(bool generation) {
    // The launcher can lower the eye ceiling for this opening without changing the player's fit.
    wchar_t height[5]{};
    if (GetEnvironmentVariableW(L"DS2VR_EYE_HEIGHT", height, 5) == 4) {
        if (std::wstring_view(height) == L"2016") return 14;
        if (std::wstring_view(height) == L"1728") return 12;
        if (std::wstring_view(height) == L"1440") return 10;
    }
    return generation ? core::kMostBlocksWithFrameGeneration : core::kMostBlocks;
}

namespace {

constexpr std::uint64_t kPatientMs = 5000;

std::atomic<decima::Size> g_asked{};  // zero: the game's own size
void* const* g_monitors = nullptr;
void* const* g_app = nullptr;
void* const* g_swapchain = nullptr;
std::atomic<bool> g_hooked = false;

// Called by the swapchain's thread. With a size asked, the game takes its sizes from it, and puts back what it borrowed.
std::uint8_t OnSize(live::Original<decima::SizeComputation>& original, void* swapchain, char* settings) {
    const decima::Size asked = g_asked.load();
    if (!asked.width) return original(swapchain, settings);
    const decima::SizeAsked borrowed(g_monitors, settings, asked);
    return original(swapchain, settings);
}

std::atomic<bool> g_lent = false;  // a size was asked since the game last had the desktop's: it must be given back

// What a global of the game holds now. Null when it holds nothing yet.
void* Held(void* const* global) {
    void* object = nullptr;
    if (global) std::memcpy(&object, global, sizeof object);
    return object;
}

PicoInputs g_pico_inputs;

PicoTarget RequestedPicoTarget() {
    const auto size = g_asked.load();
    return {Held(g_app), Held(g_swapchain), {size.width, size.height}};
}

// The VR resize and subsequent changes from the graphics menu come through here.
// Only the game decides when to apply. A request alone never authorizes a bigger pair.
std::uint8_t OnApplyGraphics(live::Original<decima::ApplyGraphics>& original, void* app) {
    if (app != Held(g_app) || !decima::ApplyPending(app)) return original(app);
    if (!g_asked.load().width) {
        g_pico_inputs.ReturnInput(GetModuleHandleW(nullptr), app);
        return original(app);
    }
    const auto target = RequestedPicoTarget();
    const auto game = GetModuleHandleW(nullptr);
    const auto id = target.app == app && target.output[0] ? g_pico_inputs.Begin(game, target) : 0;
    const auto result = original(app);
    if (id) g_pico_inputs.Applied(game, id, RequestedPicoTarget());
    return result;
}

// Tells the game to apply the display settings it holds, in its own tick, and waits for it to clear the flag. The computation
// then sees the size that is asked now, which may be none.
bool Apply(bool wait) {
    void* app = Held(g_app);
    if (!g_hooked || !app) return false;
    const auto until = GetTickCount64() + kPatientMs;
    while (decima::ApplyPending(app) && GetTickCount64() < until) Sleep(5);  // an apply that is still on its way comes first
    if (decima::ApplyPending(app) || !decima::AskForApply(app)) return false;
    if (!wait) return true;
    while (decima::ApplyPending(app) && GetTickCount64() < until + kPatientMs) Sleep(5);
    return !decima::ApplyPending(app);
}

}  // namespace

void StartRenderSize(const live::Host& host) {
    auto* place = Find(host, decima::kSizeComputation);
    g_monitors = decima::GlobalOf(Find(host, decima::kMonitorsLoad));
    g_app = decima::GlobalOf(Find(host, decima::kAppLoad));
    g_swapchain = decima::GlobalOf(Find(host, decima::kSwapChainLoad));
    g_hooked = place && g_monitors && g_app && g_swapchain && live::Hook<OnSize>::Set(host, place);
    if (!g_hooked) host.log("render size: the game keeps the size of the desktop");
    else if (auto* apply = Find(host, decima::kApplyGraphics); !apply || !live::Hook<OnApplyGraphics>::Set(host, apply))
        host.log("render size: the game keeps its own upscaling and dynamic resolution on apply");
}

void StopRenderSize() {
    GiveBackRenderSize();
    g_hooked = false;
}

bool AskRenderSize(core::PictureSize size) {
    const decima::Size asked{static_cast<std::int32_t>(size.width), static_cast<std::int32_t>(size.height)};
    if (!decima::PlausibleSize(asked)) return false;
    if (g_asked.load() == asked) return true;
    g_lent = true;  // from here the game may take the size, even if it applies it after the wait gives up
    const auto before = g_asked.exchange(asked);
    ForgetPicoInput();
    if (Apply(true)) return true;
    g_asked = before;  // the game did not take it: the size it has is the size it keeps
    return false;
}

std::array<std::int32_t, 2> ConfirmedRenderSize() {
    const auto asked = g_asked.load();
    const auto* chain = Held(g_swapchain);
    const auto* app = Held(g_app);
    if (!g_hooked || !decima::PlausibleSize(asked) || !decima::ApplyIdle(app)) return {};
    const auto sizes = decima::ReadSizes(chain);
    if (!sizes || sizes->game != asked || sizes->swapchain != asked || chain != Held(g_swapchain) ||
        asked != g_asked.load() || app != Held(g_app) || !decima::ApplyIdle(app)) return {};
    return {asked.width, asked.height};
}

void ForgetPicoInput(const PicoInput* canceled) { g_pico_inputs.Forget(canceled); }

bool FitsNativeInput(const std::array<std::int32_t, 4>& view, float scale) {
    const PicoTarget current{Held(g_app), Held(g_swapchain), ConfirmedRenderSize()};
    return g_pico_inputs.Fits(GetModuleHandleW(nullptr), current, view, scale);
}

std::optional<PicoInput> SamplePicoInput() {
    const PicoTarget current{Held(g_app), Held(g_swapchain), ConfirmedRenderSize()};
    return g_pico_inputs.Sample(GetModuleHandleW(nullptr), current, GetTickCount64());
}

std::optional<decima::dlss::OptionChange> BorrowPicoInput(const PicoInput& sample) {
    const PicoTarget current{Held(g_app), Held(g_swapchain), ConfirmedRenderSize()};
    return g_pico_inputs.Borrow(GetModuleHandleW(nullptr), sample, current, GetTickCount64());
}

bool ConfirmPicoInput(const PicoInput& sample, const decima::dlss::OptionChange& loan) {
    const PicoTarget current{Held(g_app), Held(g_swapchain), ConfirmedRenderSize()};
    return g_pico_inputs.Confirm(sample, loan, current);
}

void GiveBackRenderSize(bool exiting) {
    if (!g_lent.exchange(false)) return;
    g_asked = decima::Size{};
    ForgetPicoInput();
    if (!exiting) Apply(false);  // no new display request after the native main loop is done
}

bool RenderSizeCommand(std::string_view request, char* answer, std::size_t size) {
    if (request != "size") return false;
    const auto asked = g_asked.load();
    core::Json json;
    json.Add("ok", true).Add("hooked", g_hooked.load()).Add("asked_width", asked.width).Add("asked_height", asked.height);
    if (const auto sizes = decima::ReadSizes(Held(g_swapchain))) {
        json.Add("game_width", sizes->game.width).Add("game_height", sizes->game.height).Add("swapchain_width", sizes->swapchain.width)
            .Add("swapchain_height", sizes->swapchain.height);
    }
    std::snprintf(answer, size, "%s", json.Text().c_str());
    return true;
}

}  // namespace ds2
