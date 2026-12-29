#include "ds2/hidden_frames.h"

#include <windows.h>

#include <cstdio>

#include "core/json.h"
#include "decima/eye_records.h"
#include "decima/present_gate.h"
#include "ds2/find.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

const live::Host* g_host = nullptr;
decima::PresentGate g_gate;
const void* g_cut_every_view = nullptr;

// Render thread only.
HiddenRun g_run;
std::uint16_t g_requests = 0;
bool g_held = false, g_told = false;
std::uint64_t g_shown_before = 0;

std::atomic<std::uint64_t> g_hidden = 0, g_dropped = 0, g_opened = 0;  // left hidden, cuts dropped from a pair, frames let through
std::atomic<std::uint64_t> g_cuts = 0;  // frames for which the game asked for a cut, held or not
std::atomic<std::uint32_t> g_longest = 0;

void Tell(const decima::PresentState& state) {
    char line[360];
    const auto view = decima::ReadCutView(g_cut_every_view).value_or(decima::CutView{});
    std::snprintf(line, sizeof line,
                  "VR: the game kept %u frames in a row off the screen with first person held%s. Requests %u, kept %u, "
                  "to hide %u, presents %s. View: request %u, %d cameras, the last of table 0x%llX, held %u, until frame %u of %u. "
                  "Camera use %d%s",
                  HiddenRun::kCut, state.allowed ? ", they are shown from here on" : "", static_cast<unsigned>(g_requests), static_cast<unsigned>(state.views), state.hide,
                  state.allowed ? "allowed" : "off", view.request, view.cameras, static_cast<unsigned long long>(view.camera),
                  static_cast<unsigned>(view.held), view.until, state.frame, static_cast<int>(CurrentCameraUse()),
                  AnotherCamera() ? ", another camera" : "");
    g_host->log(line);
}

void Judge(void* renderer) {
    const auto state = g_held ? g_gate.Read(renderer) : std::nullopt;
    const bool hidden = state && state->Hidden();
    // With its request dropped a frame is shown, and the run lasts for as long as the view goes on asking.
    const bool kept = hidden || (state && (!state->allowed || (g_requests && g_run.length() >= HiddenRun::kCut)));
    const bool show = g_run.Show(kept, g_held);
    if (g_run.length() > g_longest) g_longest = g_run.length();
    if (!show) {
        if (hidden) ++g_hidden;
        if (g_told && !g_run.length()) {
            g_told = false;
            char line[96];
            std::snprintf(line, sizeof line, "VR: the game stopped hiding its frames, %llu were shown",
                          static_cast<unsigned long long>(g_opened + g_dropped - g_shown_before));
            g_host->log(line);
        }
        return;
    }
    if (!g_told) {
        g_told = true;
        g_shown_before = g_opened + g_dropped;
        Tell(*state);
    }
    if (hidden && g_gate.Show(renderer, *state)) ++g_opened;
}

}  // namespace

void BeforeViews(const void* source, decima::EyeRecords* pair, bool held) {
    if (!g_gate) return;
    g_held = held;
    const auto asked = decima::CutRequested(source);
    if (asked) ++g_cuts;
    g_requests = held ? asked : std::uint16_t{0};
    // The pair is the mod's own copy. The game's record stays as it is: its frame is let through afterwards.
    if (!g_requests || !pair || g_run.length() < HiddenRun::kCut) return;
    bool dropped = false;
    for (auto& eye : pair->records) dropped = decima::DropCut(eye.bytes.data()) || dropped;
    if (dropped) ++g_dropped;
}

void AfterViews(void* renderer) {
    if (!g_gate) return;
    const DWORD error = GetLastError();
    Judge(renderer);
    SetLastError(error);
}

void StartHiddenFrames(const live::Host& host) {
    g_host = &host;
    g_run = {};
    g_held = g_told = false;
    g_requests = 0;
    g_hidden = g_dropped = g_opened = g_cuts = 0;
    g_longest = 0;
    g_cut_every_view = Find(host, decima::kCutEveryView);
    g_gate = decima::PresentGate(Find(host, decima::kPresentDecision));
    if (!g_gate) host.log("the game's present decision was not found: frames it hides stay hidden");
}

void StopHiddenFrames() {
    g_gate = {};
    g_cut_every_view = nullptr;
}

std::string HiddenFramesReport() {
    return core::Json().Add("watching", static_cast<bool>(g_gate)).Add("hidden", g_hidden.load()).Add("longest", g_longest.load())
        .Add("cuts_dropped", g_dropped.load()).Add("shown", g_opened.load())
        .Add("cut_frames", g_cuts.load()).Text();
}

}  // namespace ds2
