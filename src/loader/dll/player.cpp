// What players get: the mod inside version.dll, started once, with VR on by itself.
#include <cstdio>
#include <string>
#include <string_view>

#include "core/json.h"
#include "core/json_read.h"
#include "core/stereo_issue.h"
#include "decima/render_stereo.h"
#include "ds2/eye_fsr.h"
#include "ds2/mod.h"
#include "core/pair_pace.h"
#include "ds2/picture_form.h"
#include "loader/controller_compatibility.h"
#include "loader/dll/player_options.h"
#include "loader/faults.h"
#include "loader/live/pad.h"
#include "loader/live/viewpoint.h"
#include "loader/player_fields.h"
#include "loader/player_measure.h"
#include "loader/player_record.h"
#include "loader/player_walk.h"
#include "loader/openxr_runtime.h"
#include "loader/present_watch.h"
#include "loader/presented.h"
#include "loader/run.h"
#include "loader/secondary_views.h"
#include "loader/vr_graphics.h"

namespace ds2vr {
namespace {

constexpr unsigned kBeatMs = 50, kAskEvery = 60;  // VR is asked for again every 3 s, until there is a headset
constexpr unsigned kCountEvery = 10;  // of those: the made pictures are counted in the log every 30 s
constexpr unsigned kInputEvery = 10'000 / kBeatMs;  // sample every 10 s for the first two minutes

// The mod asks only for its runtime, first-person camera and XR controller. The player has no command server.
Viewpoint* camera = nullptr;
void Answer(const char* request, char* answer, std::size_t size) {
    core::Json reply;
    if (std::string_view(request) != "simulator") {
        std::snprintf(answer, size, "%s", PlayerInput(*camera, request).c_str());
        return;
    } else if (const auto runtime = PlayerRuntime(); runtime.empty()) {
        reply.Add("ok", false).Add("why", "this PC has no OpenXR runtime: start the program of the headset and make it the OpenXR runtime");
    } else {
        reply.Add("ok", true).Add("headset", GetEnvironmentVariableW(L"XRSIM_DIR", nullptr, 0) == 0).Add("player", true).Add("manifest", Utf8(runtime.wstring()))
            .Add("drew_pairs", decima::RendererRestoration() == decima::RenderLeaseState::Restored);
    }
    std::snprintf(answer, size, "%s", reply.Text().c_str());
}

// With frames of the mod's own: the game's pairs so far, and how many refreshes of the headset had a made picture or a pair's own.
std::string Shown(const std::string& status) {
    std::string error;
    const auto root = core::ReadJson(status, error);
    const auto count = [&](const char* name) {
        const auto* found = root ? root->Find(name) : nullptr;
        return std::to_string(found && found->IsNumber() ? static_cast<std::uint64_t>(found->number) : 0);
    };
    return "generated frames: pairs " + count("pairs") + ", made " + count("own_made") + ", plain " + count("own_plain");
}

// VR is on whenever it can be: a headset that was not there, or went to sleep, is asked for again.
void KeepVrOn(Host& host, PlayerRecord& record, std::string& said, bool own, unsigned& in_eyes) {
    ds2::fsr::PlayerGraphicsReady(secondary_views_prepared && native_graphics_requested && graphics_trial.applied.load() != 0);
    std::string status, answer;
    if (!host.Ask("vr status", status)) return;  // the mod is off after a fault
    record.Display(status);
    const auto state = core::JsonString(status, "state");
    const auto why = core::JsonString(status, "why");
    if (const auto now = state + (why.empty() ? "" : ": " + why); now != said) {
        host.log().Line("VR is " + now);
        said = now;
    }
    in_eyes = state == "eyes" ? in_eyes + 1 : 0;
    if (own && in_eyes && in_eyes % kCountEvery == 0) host.log().Line(Shown(status));
    if (!ds2::fsr::PlayerFailure() && (state == "off" || state == "failed")) host.Ask("vr on", answer);
}

}  // namespace

void RunMod(Host& host) {
    std::string why;
    const auto options = detail::ReadPlayerOptions(host.folder());
    if (options.vr_controller_compatibility) {
        std::string reason;
        host.log().Line(PreferXInput(reason) ? "VR controller compatibility: on" :
                        "VR controller compatibility: unavailable: " + reason);
    } else {
        host.log().Line("VR controller compatibility: off");
    }
    if (!host.folder().empty()) SaveFaults(host.folder(), FaultMode::Control);
    PlayerRecord record(host);
    PlayerWalk walk(host.folder());
    PlayerMeasure measure(host.folder());
    if (!secondary_views_prepared) host.log().Line(core::StereoIssue::kSecondEye);
    if (native_graphics_requested && !PrepareGraphics(why, options.ultra ? &options.graphics : nullptr))
        host.log().Line("the game's graphics options stay as they are: " + why);
    const bool own = options.frames == 0;
    constexpr const wchar_t* heights[] = {L"1440", L"1728", L"2016", nullptr};
    SetEnvironmentVariableW(L"DS2VR_EYE_HEIGHT", heights[options.quality == 3 && own ? 2 : options.quality]);
    SetEnvironmentVariableW(L"DS2VR_OWN_FRAMES", own ? L"1" : L"0");
    core::TripleAt72(options.triple72);
    core::QuadAt80(options.quad80);
    host.log().Line(own ? "Native Framegen requested" : "Native without Framegen");
    presentation_probe::WatchPresents(nullptr);
    host.Offer(live::kPresented, PresentedPlace());
    camera = new Viewpoint(host);  // observed for the life of the pinned host
    host.AnswerWith(Answer);
    if (!host.Change({&ds2::TheMod(), nullptr, 1, {}}, why)) return;  // the log says why
    if (own) ds2::ChoosePictureForm(ds2::kPictureForms[options.picture]);
    std::string said;
    unsigned in_eyes = 0;
    core::FsrStop fsr_stop;
    // Compare menu input on either setting without logging commands or individual button presses.
    const auto start = GetTickCount64();
    for (unsigned beat = 1;; ++beat, Sleep(kBeatMs)) {
        host.Tend();
        presentation_probe::TendPresents();
        record.Tend();
        if (beat <= 12 * kInputEvery && beat % kInputEvery == 0) {
            host.log().Line("controller totals after " + std::to_string(GetTickCount64() - start) +
                            " ms: XInput polls " + std::to_string(PadPolls()) +
                            ", Windows.Gaming.Input requests blocked " + std::to_string(BlockedGamepadRequests()));
        }
        if (beat % 2 == 0) walk.Observe(host, *camera);
        if (const auto now = GetTickCount64(); measure.Wants(now)) {
            std::string status, pair;
            host.Ask("vr status", status);
            host.Ask("view pair", pair);
            const auto clear = camera->Request(Viewpoint::Action::Status).menu_clear;
            measure.Observe(now, MeasuredStatus(std::move(status), pair, clear == true), host.Now().faults,
                            GetModuleHandleW(L"xrsim.dll") || GetEnvironmentVariableW(L"XRSIM_DIR", nullptr, 0));
        }
        if (beat % kAskEvery == 0 && presentation_probe::g_handed > 0) KeepVrOn(host, record, said, own, in_eyes);
        // Catch refusals from this opening attempt as well as those between status polls.
        const auto event = fsr_stop.Once(ds2::fsr::PlayerFailure(), secondary_views_prepared);
        if (!event.empty()) host.log().Line(event);
    }
}

void TellUnknownGame(std::span<const Build> builds, const std::wstring& log) {
    std::wstring known;
    for (const auto& build : builds) known += (known.empty() ? L"" : L", ") + std::wstring(build.version.begin(), build.version.end());
    const bool portuguese = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_PORTUGUESE;
    const std::wstring text = portuguese
        ? L"O mod de VR não reconhece esta versão do jogo. O VR fica desligado, nada foi alterado e o jogo abre normalmente na tela.\n\n"
          L"Versão que o mod conhece: " + known + L"\n\nProcure uma versão mais nova do mod, ou tire o arquivo version.dll da pasta do jogo."
          L"\n\nDetalhes: " + log
        : L"The VR mod does not recognise this version of the game. VR stays off, nothing was changed and the game runs on the screen as normal.\n\n"
          L"Version the mod knows: " + known + L"\n\nLook for a newer version of the mod, or take the file version.dll out of the game's folder."
          L"\n\nDetails: " + log;
    MessageBoxW(nullptr, text.c_str(), L"DS2 VR", MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
}

}  // namespace ds2vr
