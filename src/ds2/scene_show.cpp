#include "ds2/scene_show.h"

#include <windows.h>

#include <atomic>
#include <mutex>
#include <utility>

#include "core/json.h"
#include "decima/present_gate.h"
#include "decima/scene_camera.h"
#include "ds2/find.h"
#include "ds2/player_fit.h"
#include "ds2/scene_lens.h"
#include "ds2/scene_press.h"
#include "ds2/scene_self.h"
#include "render/panel_ui.h"

namespace ds2 {
namespace {

std::atomic<SceneWay> g_way = SceneWay::Flat;
std::atomic<float> g_focus = SceneView::kSubject;
std::atomic<bool> g_asks = false;
std::atomic<decima::SceneFront> g_front = decima::SceneFront::Covered;
std::atomic<FullScene> g_full = FullScene::No;
const std::atomic<double>* g_asks_window = nullptr;
std::mutex g_lock;
std::optional<SceneHead> g_head;

bool Has(std::string_view text, std::string_view part) { return text.find(part) != text.npos; }

std::string_view PairEndOf(std::string_view line) {
    const auto at = line.rfind("pair #");
    if (at == line.npos) return {};
    line.remove_prefix(at);
    return line.substr(0, line.find(';'));
}

}  // namespace

SceneWay WayOfScene(SceneWay wanted, std::optional<bool> clear, bool asks, bool wide, bool leaves) {
    if (clear != true || wide) return SceneWay::Flat;
    const bool stays = wanted == SceneWay::Flat || (wanted == SceneWay::Around && !leaves);
    return asks && !stays ? SceneWay::Window : wanted;
}

SceneWay WayOfScene(const core::Fit& fit, std::optional<bool> clear, bool asks, bool in_depth, bool wide, bool leaves) {
    return in_depth ? WayOfScene(static_cast<SceneWay>(static_cast<int>(fit.Get(core::FitKey::SceneWay))), clear, asks, wide, leaves) : SceneWay::Flat;
}

void StartSceneShow(const live::Host& host) { g_asks_window = host.value("scene.asks_window", 0); }

ScenePrompts::Result ScenePrompts::Follow(const Frame& frame, std::uint64_t now) {
    if (frame.front != decima::SceneFront::Live) {
        *this = ScenePrompts{};
        return {false, FullScene::No, !frame.native || frame.front != decima::SceneFront::Film};
    }
    // Empty space between the D-pad and its labels can leave no evidence at either edge of the strip.
    // Keep reading available without any pixel match, before the player moves a stick.
    if (!frame.ear) ear_.Interrupt();
    const bool by_hand = ear_.Follow(frame.ear, now);
    // Hundreds of headset frames can repeat one HUD read during a stall. Only new samples
    // establish a sustained prompt or extend the reading time. The hand is tracked independently.
    const bool fresh = frame.sample && frame.sample != last_sample_;
    last_sample_ = frame.sample;
    const bool wide = wide_.Follow(fresh && frame.cut, now);
    if (!frame.sample || !frame.labels) labels_.Interrupt();
    const bool labels = labels_.Follow(fresh && frame.labels, now);
    const auto full = labels ? FullScene::Labels : wide ? FullScene::Crop : by_hand ? FullScene::Ear : FullScene::No;
    // The native frame includes the entire interface. Follow the actual picture through both directions of the fade.
    return {ask_.Follow(fresh, now), full, !frame.native};
}

void NoteSceneAsks(bool asks, FullScene full) noexcept { g_asks = asks, g_full = full; }
FullScene SceneReading() noexcept { return g_full.load(); }
decima::SceneFront FrontOfScene() noexcept { return g_front; }
bool SceneHasButton(bool exploring) noexcept {
    const auto front = FrontOfScene();
    return !exploring && (front == decima::SceneFront::Live || front == decima::SceneFront::Room);
}
std::optional<core::PanelPlane> NoPauseCard(bool may, bool exploring, std::uint64_t refused_at, const core::EyePair& eyes, std::uint64_t now) {
    constexpr float kAbove = 12;  // degrees
    static core::SubtitlePlace place{core::SubtitlePlace::kDistance, -kAbove};
    if (!may || !refused_at || now > refused_at + kNoPauseMs || SceneReading() != FullScene::No || !SceneHasButton(exploring)) return place.Restart(), std::nullopt;
    return core::PanelPlane{place.Follow(eyes, now), render::kInteractionWidth, render::kInteractionWidth * render::kRideHeight / render::kRideWidth};
}
void SettleScene(SceneWay way, decima::SceneFront front) noexcept { g_front = front, g_way = way; }

void SampleScene(const live::Host& host, bool wanted, const void* menu_ui, const void* menu_update) {
    static std::uint64_t told = 0;
    static SceneWay told_way = SceneWay::Flat;
    const auto states = wanted ? decima::ReadGameStates() : std::nullopt;
    const bool acts = states && states->Acts();
    SampleScenePause(host, wanted, acts, acts && states->Paused(), acts && states->Cutscene(), GetTickCount64());
    const auto front = states && (acts || states->Film()) ? decima::ReadSceneFront(menu_ui, menu_update, *states) : decima::SceneFront::Covered;
    if (!acts) {
        SettleScene(SceneWay::Flat, front);
        ForgetSceneBody();
        told = 0, told_way = SceneWay::Flat;
        return;
    }
    static const void* const views = Find(host, decima::kCutEveryView);
    const std::optional<bool> clear = front == decima::SceneFront::Unknown ? std::nullopt : std::optional(front == decima::SceneFront::Live);
    const auto full = SceneReading();
    const auto way = WayOfScene(PlayerFit(), clear, g_asks, core::kScenesInDepth, full != FullScene::No, g_asks_window && *g_asks_window != 0);
    if (const auto camera = way != SceneWay::Flat ? decima::ReadTopCamera(views) : std::nullopt) g_focus = SubjectOf(camera->focus);
    SettleScene(way, front);
    SampleSceneBody(host, way, GetTickCount64());
    // By numbers alone: which states the game raises in a scene was read in its file, and only his play shows it.
    if (told == states->low && told_way == way) return;
    told = states->low, told_way = way;
    char line[200];
    std::snprintf(line, sizeof line, "VR: a scene, states 0x%llX and 0x%llX, menu %s: %s%s", static_cast<unsigned long long>(states->low),
                  static_cast<unsigned long long>(states->high), !clear ? "unknown" : *clear ? "clear" :
                  front == decima::SceneFront::Film ? "clear during a film" : "or something else has it",
                  way == SceneWay::Eyes ? "through his eyes" : way == SceneWay::Around ? "around him" : way == SceneWay::Window ? "in the window" : "flat",
                  clear != true ? "" : full == FullScene::Labels ? ", for an answer to choose (separate labels)" :
                  full == FullScene::Crop ? ", for an answer to choose (strip edge)" : full == FullScene::Ear ? ", hand at ear" : "");
    host.log(line);
}

SceneWay WantedScene() noexcept { return g_way; }
float SceneFocus() noexcept { return g_focus; }

void ForgetScene() noexcept {
    SettleScene(SceneWay::Flat, decima::SceneFront::Covered);
    NoteSceneAsks(false, FullScene::No);
    ForgetSceneBody();
    const std::lock_guard lock(g_lock);
    g_head.reset();
}

void PublishSceneHead(const SceneHead& head) {
    const std::lock_guard lock(g_lock);
    g_head = head;
}

std::optional<SceneHead> LastSceneHead() {
    const std::lock_guard lock(g_lock);
    return g_head;
}

std::string SceneLead::Follow(SceneWay way, std::string kept, const Ask& ask) {
    if (way == SceneWay::Flat || fallback_) return {};
    auto pair = Has(kept, "\"ok\": true") && Has(kept, "\"requested\": true") ? std::move(kept) : ask("view pair");
    if (FailedSince(pair)) {
        fallback_ = true;
        ask("view pair off");
        return pair;
    }
    if (Has(pair, "\"requested\": true") || Has(pair, "\"restoring\": true")) return pair;
    // The sample may still be the one of his own first person: the renderer is the same one.
    if (!Has(pair, "\"state\": \"ready\"")) {
        ask("view pair sample");
        return pair;
    }
    auto run = ask("view pair scene kept");
    if (Has(run, "\"ok\": true") && Has(run, "\"requested\": true")) {
        paired_ = true;
        previous_end_ = core::JsonString(run, "ended");
    }
    if (Has(run, "no valid sample") || Has(run, "sampled route changed")) ask("view pair sample");
    return run;
}

void SceneLead::Leave() {
    previous_end_.clear();
    first_flat_ = 0;
    paired_ = fallback_ = shown_ = false;
}

bool SceneLead::FailedSince(const std::string& status) {
    if (!paired_) return false;
    const auto line = core::JsonString(status, "ended");
    const auto pair = PairEndOf(line);
    if (pair.empty() || pair == PairEndOf(previous_end_)) return false;
    paired_ = false;
    return !Has(pair, kSceneOver) && !Has(pair, "first person") && !Has(pair, "headset's head") &&
           !Has(pair, "the game gave its camera back") && !Has(pair, " stopped") && !Has(pair, "pulse expired");
}

bool SceneLead::ShowedFlat(std::uint64_t picture) {
    if (!fallback_ || shown_ || !picture) return false;
    if (!first_flat_) first_flat_ = picture;
    shown_ = first_flat_ != picture;
    return shown_;
}

}  // namespace ds2
