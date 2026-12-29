#include "ds2/scene_self.h"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <tuple>

#include "decima/strand_hair.h"
#include "ds2/find.h"
#include "ds2/scene_eyes.h"

namespace ds2 {
namespace {

using Place = std::array<double, 3>;

std::mutex g_lock;
SceneSelf g_self;
std::atomic<const void*> g_headless = nullptr;  // the one of g_self, for every model that the game goes over

std::uintptr_t g_hair_table = 0;
std::atomic<std::uint64_t> g_hair_gone_at = 0;  // when hair of his was last left out of a frame

// The game says anew in each frame whether it draws this hair, just before it comes here.
bool OnStrandHair(live::Original<decima::UpdateStrandHair>& original, void* hair, const void* a, const void* b, const void* c, const void* d,
                  const void* e, const void* f, const void* g) {
    if (const auto* player = g_headless.load(); player && decima::LeaveOutStrandHair(hair, player, g_hair_table)) g_hair_gone_at = GetTickCount64();
    return original(hair, a, b, c, d, e, f, g);
}

// Under the lock, so that what one thread clears cannot come back from what the other had read before.
template <class Change>
void Tell(Change&& change) {
    const std::lock_guard lock(g_lock);
    change(g_self);
    g_headless = g_self.headless();
}

double Apart(const Place& a, const Place& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

// By numbers alone, on a change and at most once a second: whether a scene moves this body is data of each scene, and only his play tells.
void Log(const live::Host& host, const std::optional<decima::SceneBody>& body, const std::optional<SceneSelf::View>& view, bool left_out, std::uint64_t now) {
    static std::uint64_t told_at = 0;
    static std::tuple<bool, bool, bool, bool, SceneWay, bool, bool> told{};
    const auto seen = view ? view->seen : SceneWay::Flat;
    const bool shorn = left_out && now < g_hair_gone_at.load() + 1000;
    const std::tuple state{body.has_value(), body && body->bound, body && body->hidden, body && body->trunk, seen, left_out, shorn};
    if (state == told || now - told_at < 1000) return;
    told = state, told_at = now;
    char line[200];
    const double away = body && body->trunk && view ? Apart(body->trunk->head, view->camera) : -1;
    std::snprintf(line, sizeof line, "VR: his body in the scene: %s, %s, head %s, %.1f m from the film's camera, seen %s%s%s",
                  !body ? "unknown" : body->bound ? "moved by it" : "not moved by it", !body || body->hidden ? "hidden" : "shown",
                  body && body->trunk ? "read" : "unread", away,
                  seen == SceneWay::Eyes ? "through his eyes" : seen == SceneWay::Around ? "around him" : "on the screen", left_out ? ", without his head" : "",
                  shorn ? " and the hair on it" : "");
    host.log(line);
}

}  // namespace

bool HeadInTheWay(const std::optional<decima::SceneBody>& body, const std::optional<Place>& eyes, bool left_out) {
    return body && body->trunk && eyes && Apart(body->trunk->head, *eyes) < kInsideHead + (left_out ? .1 : 0);
}

void SceneSelf::Want(SceneWay way) {
    way_ = way;
    if (way != SceneWay::Eyes && way != SceneWay::Around) headless_ = nullptr;
}

void SceneSelf::Show(const View& view) {
    view_ = view;
    // At once, for a cut can take him away from the head: the next reading is a frame away.
    if ((view.seen != SceneWay::Eyes && view.seen != SceneWay::Around) || !HeadInTheWay(Body(view.at), view.eyes, true)) headless_ = nullptr;
}

void SceneSelf::Fall() {
    if (view_) view_->seen = SceneWay::Flat;
    headless_ = nullptr;
}

void SceneSelf::Read(std::optional<decima::SceneBody> body, std::uint64_t now) {
    // One lost reading would take him out of his character's head and back, and turn him.
    if (body && !body->trunk && body->bound && !body->hidden && body_ && body_->trunk && !body_->held && body_->player == body->player &&
        now - pose_at_ <= kHoldMs) body->trunk = body_->trunk, body->held = true;
    else pose_at_ = now;
    body_ = body;
    // A picture that is no longer drawn has nobody in it: the game's own may be on the screen by now.
    const bool stands = (way_ == SceneWay::Eyes || way_ == SceneWay::Around) && view_ && now - view_->at <= kFreshMs &&
                        (view_->seen == SceneWay::Eyes || view_->seen == SceneWay::Around);
    const bool before = body && headless_ == body->player;
    headless_ = stands && HeadInTheWay(body, view_->eyes, before) ? body->player : nullptr;
}

std::optional<decima::SceneBody> SceneSelf::Body(std::uint64_t now) const {
    return body_ && now - pose_at_ <= (body_->held ? kHoldMs : kFreshMs) ? body_ : std::nullopt;
}

void StartSceneSelf(const live::Host& host) {
    void* update = Find(host, decima::kUpdateStrandHair);
    const auto table = decima::StrandHairTable(update);
    g_hair_table = table.value_or(0);
    if (!table || !live::Hook<OnStrandHair>::Set(host, update)) host.log("a scene through his eyes: his hair stays in view, its update was not found");
}

void SampleSceneBody(const live::Host& host, SceneWay way, std::uint64_t now) {
    static const auto tables = decima::ResolveSceneBodyTables(Find(host, decima::kSkinnedModelEvaluate));
    static decima::SceneBodyReader reader;
    static std::uint64_t read_at = 0;
    if (way == SceneWay::Flat) return ForgetSceneBody();
    Tell([&](SceneSelf& self) { self.Want(way); });
    // The window needs none of it but for the log.
    if (!tables || (way == SceneWay::Window && now - read_at < 500)) return;
    read_at = now;
    const auto body = reader.Read(*tables);
    std::optional<SceneSelf::View> view;
    bool left_out = false;
    Tell([&](SceneSelf& self) {
        self.Read(body, GetTickCount64());
        view = self.view(), left_out = self.headless() != nullptr;
    });
    Log(host, body, view, left_out, now);
}

void ForgetSceneBody() noexcept {
    Tell([](SceneSelf& self) { self = {}; });
}

void NoteSceneView(SceneWay seen, const Place& camera, const Place& eyes) {
    Tell([&](SceneSelf& self) { self.Show({seen, camera, eyes, GetTickCount64()}); });
}

void NoteOwnView() {
    Tell([](SceneSelf& self) { self.Fall(); });
}

std::optional<decima::SceneBody> LastSceneBody() {
    const std::lock_guard lock(g_lock);
    return g_self.Body(GetTickCount64());
}

LeftOut PartsToLeaveOut(const void* hands_only, const void* model, const decima::PlayerMeshTables& tables, decima::GloveReport* report,
                        const std::bitset<decima::GloveMeshes::kCapacity>& forced) {
    if (hands_only) return {hands_only, decima::FindGloveMeshes(model, hands_only, tables, report, forced)};
    const auto* player = g_headless.load();
    return {player, player ? decima::FindHeadMeshes(model, player, tables) : std::nullopt};
}

}  // namespace ds2
