#include "ds2/scene_pair.h"

#include <windows.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numbers>

#include "core/json.h"
#include "decima/present_gate.h"
#include "ds2/dual_view_trial.h"
#include "ds2/find.h"
#include "ds2/mod.h"
#include "ds2/view_report.h"

namespace ds2 {
namespace {

std::string Ask(const std::string& request) {
    static thread_local std::array<char, 16384> answer;
    answer[0] = 0;
    SessionCommand(request.c_str(), answer.data(), answer.size());
    return answer.data();
}

std::optional<decima::TopCamera> CameraNow(const live::Host& host) {
    static const void* const place = Find(host, decima::kCutEveryView);
    return decima::ReadTopCamera(place);
}

std::string FrameJson(const SceneFrame& frame) {
    if (!frame.pair) return "null";
    return core::Json().Add("pair", frame.pair).Add("tick_ms", frame.ms).Add("cut", frame.cut).Add("restart", frame.restart)
        .Add("shown", frame.window ? "window" : "around").Add("fade", frame.light)
        .Raw("camera", views::Numbers(frame.camera)).Raw("eyes", views::Numbers(frame.eyes))
        .Raw("forward", views::Numbers(frame.forward)).Raw("looks", views::Numbers(frame.looks))
        .Add("up_z", frame.up_z).Add("near_m", frame.near_plane).Text();
}

// The run starts from a dry sample of a pair, which the renderer builds with one of its next pictures. One that came to nothing is asked
// for again while there is time.
std::string Start(const live::Host& host, std::string_view duration) {
    const auto request = ParseSceneRequest(duration, DualViewTrial::kMaximumMs);
    const bool around = request && request->way == SceneWay::Around;
    if (!request || request->kept || duration.find(' ', around ? duration.find(' ') + 1 : 0) != duration.npos) return core::Json().Add("ok", false).Add("why", "scene pair MS [around], or scene pair off").Text();
    const auto camera = CameraNow(host);
    const float subject = SubjectOf(camera ? camera->focus : std::nullopt);
    const auto wanted = "view pair scene " + std::to_string(request->duration_ms) + (around ? " around " : " ") + std::to_string(subject);
    auto why = core::JsonString(Ask("view pair sample"), "why");
    for (const auto until = GetTickCount64() + 500;;) {
        Sleep(10);
        const bool late = GetTickCount64() >= until;
        const auto state = core::JsonString(Ask("view pair"), "state");
        if (state == "ready") why = core::JsonString(Ask(wanted), "why");
        if (state == "ready" && why.empty()) break;
        if (late) {
            if (why.empty()) why = "the renderer built no sample of a pair in time: " + state;
            break;
        }
        if (state == "pending" || state == "building") continue;
        const auto refused = core::JsonString(Ask("view pair sample"), "why");
        if (!refused.empty()) why = refused;
    }
    return core::Json().Add("ok", why.empty()).Add("why", why).Add("subject_m", subject).Text();
}

}  // namespace

std::string ScenePairWord(const std::optional<SceneRun>& run) {
    if (!run) return "off";
    if (run->requested) return run->pairs ? "drawing" : "warming";
    if (run->ended != "stopped" && run->ended != "pulse expired") return "ended: " + std::string(run->ended);
    return run->restoring ? "restoring" : "off";
}

std::string SceneJson(const std::optional<decima::GameStates>& states, const std::optional<decima::TopCamera>& camera, const std::optional<SceneRun>& run) {
    std::string raised;
    for (int state = 0; states && state < 128; ++state) {
        if (!((state < 64 ? states->low >> state : states->high >> (state - 64)) & 1)) continue;
        raised += (raised.empty() ? "" : ", ") + std::to_string(state);
    }
    core::Json shown;
    shown.Add("marked", camera && camera->scenes).Raw("focus_m", camera && camera->focus ? views::Numbers(*camera->focus) : "null");
    core::Json reply;
    reply.Add("ok", states && camera).Raw("states", '[' + raised + ']').Raw("camera", shown.Text()).Add("pair", ScenePairWord(run));
    if (run) reply.Add("subject_m", run->view.subject).Add("eyes_m", run->view.eyes).Add("screen_m", run->view.width).Add("shown", run->around ? "around" : "window").Add("pairs", run->pairs);
    if (run && run->around) {
        // Degrees to the left of the world's own +Y.
        const auto heading = [](const std::array<float, 3>& axis) { return std::atan2(-axis[0], axis[1]) * 180 / std::numbers::pi_v<float>; };
        reply.Raw("stand", core::Json().Raw("at", views::Numbers(run->at)).Add("faces", heading(run->faces)).Add("looks", heading(run->looks)).Text());
    }
    if (run) {
        const auto& f = run->frames;
        reply.Raw("shot", f.latest.pair ? core::Json().Add("run", run->run).Raw("before", FrameJson(f.before))
                                          .Raw("first", FrameJson(f.first)).Raw("latest", FrameJson(f.latest)).Text() : "null");
    }
    if (!states) reply.Add("why", "the game's states cannot be read");
    else if (!camera) reply.Add("why", "the game shows no camera that can be read");
    return reply.Text();
}

bool SceneCommand(const live::Host& host, std::string_view request, char* answer, std::size_t size) {
    constexpr std::string_view kPair = "scene pair ";
    std::string reply;
    if (request == "scene") reply = SceneJson(decima::ReadGameStates(), CameraNow(host), LastSceneRun());
    else if (request == "scene pair off") {
        Ask("view pair off");
        reply = core::Json().Add("ok", true).Text();
    } else if (request.starts_with(kPair)) {
        reply = Start(host, request.substr(kPair.size()));
    } else {
        return false;
    }
    std::snprintf(answer, size, "%s", reply.c_str());
    return true;
}

}  // namespace ds2
