#include "ds2/view_probe.h"

#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <mutex>

#include "core/json.h"
#include "core/screen.h"
#include "decima/eye_records.h"
#include "decima/menu.h"
#include "decima/present_gate.h"
#include "decima/rain.h"
#include "decima/record.h"
#include "ds2/head_pulse.h"
#include "ds2/hidden_frames.h"
#include "ds2/lens_gap.h"
#include "decima/head_view.h"
#include "decima/stereo.h"
#include "decima/view_match.h"
#include "ds2/dual_view_trial.h"
#include "ds2/dlss_frames.h"
#include "ds2/eye_dlss.h"
#include "ds2/eye_tiles.h"
#include "ds2/eyes.h"
#include "ds2/find.h"
#include "ds2/one_eye.h"
#include "ds2/pair_path.h"
#include "ds2/profile_watch.h"
#include "ds2/qpc.h"
#include "ds2/render_size.h"
#include "ds2/scene_eyes.h"
#include "ds2/scene_lens.h"
#include "ds2/scene_self.h"
#include "ds2/scene_show.h"
#include "ds2/scene_sites.h"
#include "ds2/scene_stand.h"
#include "ds2/scope_gate.h"
#include "ds2/startup_camera.h"
#include "ds2/steady_camera.h"
#include "ds2/steering.h"
#include "ds2/view_path.h"
#include "ds2/view_report.h"

namespace ds2 {
namespace {

using namespace views;

std::atomic<bool> g_armed = false;
bool g_hooked = false;  // only the command and the stop path touch this
std::mutex g_lock;
Report g_report;

// Only the render thread's producer scope claims a builder call; stop voids scopes (and TLS left by a disabled detour).
struct ProducerScope {
    std::uint64_t generation = 0;
    unsigned depth = 0;
    Construction sample;
    std::optional<PathCapture> path;
    bool tracked = false;
};
thread_local ProducerScope g_producer;
std::atomic<std::uint64_t> g_build_generation = 0;  // odd while armed
bool g_builder_hooked = false, g_producer_hooked = false;
BuildReport g_build_report;

HeadPulse g_head;
SceneSites g_scene_sites{};
std::optional<Route> g_route, g_head_route;
std::string_view g_route_issue = "no renderer observation";
std::string g_lens_gap;  // what the lens check saw when it last gave the lease up, for the end that carries this number
std::uint64_t g_lens_gap_for = 0;
std::uint32_t g_wide_kept = 0;  // lenses of the first person held through a zoom of more than a tenth, and the last one's ratio
float g_wide_ratio = 0;
std::uint64_t g_applied = 0, g_verified = 0, g_last_verified = 0;
std::uint64_t g_head_board = 0;  // the continuous board ride on which this lease produced a named view

PairTrial g_pair;
std::uint64_t g_trial_id = 0;
DualViewTrial g_dual;
std::atomic<bool> g_dual_activity = false;
std::uint64_t g_dual_id = 0, g_dual_context_at = 0;
float g_dual_half_width = 0;
std::uint64_t g_run_until = 0;  // a menu or a cutscene interrupts a run, and it resumes until then
std::optional<decima::EyeRecords> g_last_pair;  // of the run in progress
std::uintptr_t g_dual_service = 0;
SceneSites g_dual_sites{};
std::optional<SceneView> g_scene;  // the last run was from the camera that the game holds: `scene pair`
decltype(live::Host::stereo_frame) g_stereo_frame = nullptr;
std::atomic<decltype(live::Host::stereo_frame)> g_give_back = nullptr;
std::optional<decima::RenderSettings> g_last_profile;
ProfileWatch g_profile_watch;
std::optional<DualViewFrame> g_last_frame;
std::optional<decima::RenderOutput> g_output;

// A new command and an automatic return from a screen must validate the very same dry sample. `zooms`: the lens of a scene may move from
// one picture to the next.
bool PairSampleReady(bool zooms = false) {
    return g_pair.state == "ready" && g_pair.flags == 1 && g_pair.route && g_route &&
           (zooms || SamePairProjection(g_pair.route->frustum, g_pair.route->projection, g_route->frustum, g_route->projection));
}

#include "ds2/pair_run.inl"

void CheckSource(const Observation& observation, const void* renderer, std::uint64_t now) {
    const auto previous = !g_head.Requested() ? g_route : std::nullopt;
    g_route.reset();
    const auto& source = observation.views;
    const auto& build = g_build_report.last;
    if (!source || source->count != 1 || source->size != 1 || source->flags != 1 || !source->view ||
        source->view->index != 0 || source->view->flags != 1) {
        g_route_issue = "the consumer did not receive the observed single-view shape";
    } else if (!build || build->producer_index != 0 || build->thread != observation.thread ||
               observation.tick < build->tick || now - build->finished_ms > HeadPulse::kFreshnessMs ||
               MatchesOutput(*build) != true) {
        g_route_issue = "no recent matching camera from the primary producer";
    } else {
        const auto& view = *source->view;
        const auto& rect = view.viewport;
        if (rect[2] <= rect[0] || rect[3] <= rect[1] || !decima::ValidCamera(view.camera)) {
            g_route_issue = "the consumer camera or viewport is invalid";
        } else if (!decima::SameProjectedView(*build->produced, view)) {
            g_route_issue = "the consumer camera differs from the produced camera";
        } else {
            const auto& produced = build->produced->camera;
            g_route = Route{{reinterpret_cast<std::uintptr_t>(renderer), build->thread, build->sequence, rect},
                            now, view.camera.frustum, produced.camera_to_projected,
                            view.camera.camera_to_projected == produced.camera_to_projected &&
                                view.camera.world_to_projected == produced.world_to_projected};
            if (previous) g_route->ObservePrevious(*previous);
            g_route_issue = {};
        }
    }
    if (!g_head.Active(now)) return g_startup_camera.Observe(g_route ? &*g_route : nullptr, g_dual, now);
    if (!g_route || !g_head_route || g_route->frame.thread != g_head_route->frame.thread) {
        g_head.Cancel("the renderer's single-view route changed");
    } else if (g_route->Left(*g_head_route, g_last_verified || build->pulse == g_head.id())) {
        g_lens_gap = DescribeLensGap(g_route->frustum, g_head_route->frustum);
        g_head.LostView("the renderer's single-view route changed");
        g_lens_gap_for = g_head.ended().count;
    } else if (build->pulse == g_head.id()) {
        // Match the head on the verified single view. Waiting for a presented pair here would block the first one.
        if (build->head) {
            g_route->frame.head = ViewHead::Tracked;
            g_head_board = CurrentBoardVisit();
        }
        else if (build->fading_head) g_route->frame.head = ViewHead::Fading;
        if (build->sequence != g_last_verified) {
            g_last_verified = build->sequence;
            ++g_verified;
        }
    }
}

struct SourceObservation {
    std::uint64_t sample = 0;
    std::optional<Route> route;
};

SourceObservation Observe(const void* renderer, const void* source) {
    const std::lock_guard lock(g_lock);
    if (!g_armed) return {};

    g_report.last = Observation{GetCurrentThreadId(), QpcTicks(), decima::ReadSourceViews(source)};
    ++g_report.calls;
    const auto& views = g_report.last->views;
    if (!views || (views->count == 1 && !views->view)) ++g_report.read_failures;
    if (views && views->count == 1) ++g_report.single_views;
    if (views && views->count > 1) ++g_report.multiple_views;
    if (g_build_generation & 1U) CheckSource(*g_report.last, renderer, GetTickCount64());
    g_dual.Observe(g_route ? std::optional{g_route->frame} : std::nullopt);
    ResumeRun(GetTickCount64());
    return {g_pair.state == "pending" ? g_pair.sequence : 0, g_route};
}

// Exercise both builders on private copies. A trial never passes its pair to the live renderer.
void SamplePair(const void* renderer, const void* source, std::uint64_t sequence) {
    PairTrial trial;
    decima::ViewFrustum head;
    {
        const std::lock_guard lock(g_lock);
        if (g_pair.state != "pending" || g_pair.sequence != sequence) return;
        const auto now = GetTickCount64();
        if (now >= g_pair.deadline || !g_armed || !(g_build_generation & 1U) || !g_route ||
            g_route->frame.thread != GetCurrentThreadId() || now - g_route->seen_ms > HeadPulse::kFreshnessMs ||
            !g_report.last || g_producer.depth != 0) {
            g_pair.state = "route lost";
            return;
        }
        g_pair.state = "building";
        trial = g_pair;
        trial.tick = g_report.last->tick;
        trial.route = g_route;
        head = g_route->frustum;
    }
    trial.settings = decima::ObserveRenderSettings(renderer);
    if (trial.settings && decima::ScaledPico(*trial.settings)) {
        trial.route->frame.pico_output = ConfirmedRenderSize();
        trial.pico = SamplePicoInput();
    } else ForgetPicoInput();
    trial.state = "builder refused";
    if (const auto pair = MakeEyes(source, head, trial.builders, trial.route->frame.viewport)) {
        trial.flags = pair->flags;
        trial.left = decima::ReadProducedCamera(pair->left().bytes.data());
        trial.right = decima::ReadProducedCamera(pair->right().bytes.data());
        if (trial.left && trial.right) trial.state = "ready";
    }
    const std::lock_guard lock(g_lock);
    if (g_pair.sequence == trial.sequence) g_pair = trial;
}

std::optional<decima::EyeRecords> PreparePair(void* renderer, const void* source, const std::optional<Route>& route) {
    const std::lock_guard lock(g_lock);
    const auto now = GetTickCount64();
    const auto frame = route ? std::optional{route->frame} : std::nullopt;
    g_last_frame = frame;
    if (g_dual.Check(frame, now, EyeScale())) {
        if (!g_pair.route || g_producer.depth != 0) {
            g_dual.Cancel("the primary camera route changed");
        } else if (!RunHasCamera(now)) {
            g_dual.Cancel(LostCamera());
        } else if (RunKnown()) {
            if (!g_dual.leased()) {
                g_last_profile = decima::ObserveRenderSettings(renderer);
                BeginProfile();
            }
            bool ready = false;
            if (g_dual.Ready(GetTickCount64())) {
                const auto left = g_dual.leased() ? g_last_profile : std::nullopt;
                const auto found = left ? decima::ObserveRenderSettings(renderer) : std::nullopt;
                const bool acquired = g_stereo_frame(renderer, true, g_dual.eye_scale());
                g_last_profile = decima::ObserveRenderSettings(renderer);
                g_profile_watch.Look(left, found, acquired);
                ready = g_dual.Confirm(*frame, acquired ? g_last_profile : std::nullopt, route->unjittered,
                                       GetTickCount64());
            }
            if (ready) {
                auto pair = EyesOfRun(source, *route);
                if (GetTickCount64() - now >= HeadPulse::kFreshnessMs) g_dual.Cancel("the eye builders stalled");
                else if (!pair || pair->flags != 1) g_dual.Cancel("the native eye builders rejected the pair");
                else if (g_dual.dlss() && !SendEyesToDlss(renderer, *pair)) g_dual.Cancel("the pair cannot go through DLSS");
                else if (RunHasCamera(GetTickCount64()) &&
                         decima::ObserveRenderSettings(renderer) == g_dual.stereo_profile() && g_dual.Ready(GetTickCount64())) {
                    g_dual.Submitted();
                    if (g_shot.scene) {
                        const auto& camera = route->frustum;
                        g_scene_frames.Accept({g_dual.submitted(), now, g_shot.cut, g_shot.restart, g_shot.screen, g_shot.light,
                                               g_shot.camera, g_shot.eyes, camera.axis_forward, g_shot.looks, camera.axis_up[2], camera.near_plane});
                    }
                    g_last_pair = pair;
                    return pair;
                } else {
                    g_dual.Cancel("the render context changed while building the pair");
                }
            }
        }
    }

    const bool release = g_dual.TakeRelease(GetTickCount64());
    if (release) g_stereo_frame(renderer, false, g_dual.eye_scale());
    if (!g_dual.leased()) RestEyeDlss();
    if (!release && g_dual.WaitingForRestore(GetTickCount64())) {
        // Retry any pending restoration on the same native callback while observing the restored viewport.
        g_stereo_frame(renderer, false, g_dual.eye_scale());
        // View observation may have just been stopped. Check the native viewport without rearming it.
        const auto native = frame ? std::nullopt : decima::ReadSourceViews(source);
        if (native && native->count == 1 && native->size == 1 && native->flags == 1 &&
            native->view && native->view->index == 0 && native->view->flags == 1) {
            g_last_frame = DualViewFrame{reinterpret_cast<std::uintptr_t>(renderer), GetCurrentThreadId(), 0,
                                         native->view->viewport};
        }
        g_last_profile = decima::ObserveRenderSettings(renderer);
        if (g_last_frame) g_dual.ConfirmRestore(*g_last_frame, g_last_profile);
        g_startup_camera.Observe(route ? &*route : nullptr, g_dual, GetTickCount64());
    }
    g_dual_activity = g_dual.requested() || g_dual.releasing();
    return {};
}

std::uint64_t OnSourceSet(live::Original<decima::SourceSetConsumer>& original, void* renderer, const void* source,
                         void* a3, void* a4, void* a5, void* a6, void* a7, void* a8) {
    HookTimer timer(Timed::SourceSet);
    if (!g_dual_activity) {
        if (const auto give_back = g_give_back.load()) give_back(renderer, false, EyeScale());  // at once when there is nothing to give
    }
    if (!g_armed && !g_dual_activity) {
        TellShot(false);
        RestEyeDlss();
        auto dlss = UsePreparedEyeDlss({});
        return timer.Aside([&] { return original(renderer, source, a3, a4, a5, a6, a7, a8); });
    }
    const DWORD error = GetLastError();
    const auto observed = Observe(renderer, source);
    if (observed.sample) SamplePair(renderer, source, observed.sample);
    auto pair = g_dual_activity ? PreparePair(renderer, source, observed.route) : std::nullopt;
    if (!pair) SendViewToDlss(source);
    TellShot(pair.has_value());
    const auto shot = pair ? g_shot : SceneShot{};
    BeforeViews(source, pair ? &*pair : nullptr, (pair && !shot.scene) || g_head.Requested());  // what a cut of a scene hides stays hidden
    GameEyes().Drew(pair.has_value(), GetTickCount64(), shot.screen);
    const auto& sample = g_producer.sample;
    const auto result = [&] {
        const auto draw_at = QpcTicks();
        auto head = BoardPictureHead({pair && sample.pulse ? sample.head : 0, sample.stale_head ? core::HeadMiss::Stale : core::HeadMiss::NoSerial},
                                     pair.has_value(), observed.route ? &observed.route->frustum : nullptr);
        const auto draw = pair && !shot.screen ? NewNativeDraw(draw_at) : NativeDraw{};  // no number: nothing more is made of it for the eyes
        head.draw_id = draw.id;
        one_eye::Drew(draw.id);
        head.draw_qpc = draw.id ? draw_at : 0;
        head.pose_lease = head.serial ? sample.pulse : 0, head.lens = pair ? PairLens() : 0;
        NameSceneHead(head, shot);
        GameHeads().Drew(head, draw_at);
        const auto two = pair ? one_eye::Sent(*pair) : decima::EyeSourceSet{};
        auto dlss = UsePreparedEyeDlss(draw);
        SetLastError(error);
        return timer.Aside([&] { return original(renderer, pair ? &two : source, a3, a4, a5, a6, a7, a8); });
    }();
    AfterViews(renderer);
    if (pair || observed.sample) {
        const DWORD returned = GetLastError();
        if (pair) decima::LendPlanes(source, pair->right());
        const auto output = decima::ReadRenderOutput(renderer);
        const std::lock_guard lock(g_lock);
        g_output = output;
        SetLastError(returned);
    }
    return result;
}

SteadyCamera g_steady;  // only for the thread that builds the main camera, apart from crouched()

void RejectHead(std::uint64_t id, const char* why) {
    const std::lock_guard lock(g_lock);
    if (g_head.id() == id && g_head.Active(GetTickCount64())) g_head.Cancel(why);
}

std::optional<HeadInput> PrepareHead(const void* source, std::optional<decima::ViewFrustum> native) {
    if (!g_head.Requested()) return {};
    const auto use = LensUse();
    std::uint64_t id, serial;
    bool stale, fading;
    std::uintptr_t service;
    core::Pose delta;
    float turned;
    SceneSites sites;
    {
        const std::lock_guard lock(g_lock);
        const auto now = GetTickCount64();
        if (!g_head.Ready(now)) return {};
        if (!AcceptMainView(native, now)) return {};
        const auto first = g_head_route->frustum;
        const float ratio = g_scope_gate.Lens(native->right / first.right, now);
        if (!KeepLens(*native, first, use)) {
            if (use != CameraUse::Native) {
                g_lens_gap = DescribeLensGap(*native, first);
                g_head.LostView("the native lens is not the first-person one");
                g_lens_gap_for = g_head.ended().count;
            } else g_head.Cancel("the native interaction owns the camera");
            return {};
        }
        if (!(ratio > 0.8f && ratio < 1.25f)) {
            ++g_wide_kept;
            g_wide_ratio = ratio;
        }
        id = g_head.id();
        service = g_head.service();
        delta = g_head.Delta(now).value_or(core::Pose{});
        serial = g_head.Serial(now);
        stale = !serial && g_head.SampleExpired(now);
        fading = !serial && g_head.Fading(now);
        turned = g_head.turned();
        sites = g_scene_sites;
    }
    if (!decima::IsMainViewBuilderCall()) return RejectHead(id, "the primary builder call was not found on the stack"), std::nullopt;
    if (!CameraContextClear(sites) || !decima::CameraFlagStillEnabled(service)) {
        RejectHead(id, "the render thread could not confirm first person with a clear menu");
        return {};
    }
    const auto stream = serial && !AnotherCamera() ? id : 0;
    const auto neutral = FollowLocalCamera(g_steady, *native, delta, turned, stream);
    one_eye::Riding(g_steady.riding());
    if (decima::rain::Falls()) one_eye::Rained(GetTickCount64());
    const auto copy = decima::CopyFrustumWithHeadPose(source, delta, &neutral);
    if (!copy || !SameLens(copy->view, *native)) {
        RejectHead(id, "the native frustum could not accept the head pose");
        return {};
    }
    const std::lock_guard lock(g_lock);
    if (g_head.id() != id || !g_head.Ready(GetTickCount64())) return {};
    return HeadInput{id, serial, *copy, neutral, stale, fading};
}

bool OnCameraState(live::Original<decima::CameraStateSetFromFrustum>& original, void* state, const void* frustum) {
    HookTimer timer(Timed::CameraState);
    const auto generation = g_build_generation.load();
    if (!(generation & 1U) || g_producer.generation != generation || g_producer.depth != 1) {
        return timer.Aside([&] { return original(state, frustum); });
    }
    if (++g_producer.sample.builder_calls != 1) {
        if (g_producer.sample.pulse) RejectHead(g_producer.sample.pulse, "the producer called more than one builder");
        return timer.Aside([&] { return original(state, frustum); });
    }

    const DWORD before = GetLastError();
    if (g_dual_activity && g_producer.sample.producer_index == 0) timer.Aside([] { GamePairClock().BeforeCamera(); });
    g_producer.sample.input = decima::ReadViewFrustum(frustum);
    const auto head = PrepareHead(frustum, g_producer.sample.input);
    if (head) {
        g_producer.sample.pulse = head->id, g_producer.sample.head = head->serial;
        g_producer.sample.stale_head = head->stale;
        g_producer.sample.fading_head = head->fading;
        g_producer.sample.neutral = head->neutral;
    }
    if (g_producer.sample.input) g_producer.path = BeginPathFrame();
    SetLastError(before);
    const bool success = timer.Aside([&] { return original(state, head ? head->frustum.bytes.data() : frustum); });
    const DWORD after = GetLastError();
    if (g_producer.generation == generation && g_build_generation == generation) {
        auto& sample = g_producer.sample;
        sample.builder_succeeded = success;
        if (success) sample.built = decima::ReadCameraState(state);
        if (head) {
            const std::lock_guard lock(g_lock);
            if (g_head.id() == head->id) {
                ++g_applied;
                if (!sample.built || !decima::ValidCamera(*sample.built) || sample.built->frustum != head->frustum.view ||
                    !g_head_route || sample.built->camera_to_projected != g_head_route->projection) {
                    g_head.Cancel("the native builder returned a different camera");
                } else g_producer.tracked = true;
            }
        }
    }
    SetLastError(after);
    return success;
}

void OnRecordProducer(live::Original<decima::ViewRecordProducer>& original, void* owner, const void* config,
                      std::int32_t index, void* record, void* context) {
    HookTimer timer(Timed::RecordProducer);
    const auto generation = g_build_generation.load();
    if (!(generation & 1U)) {
        timer.Aside([&] { original(owner, config, index, record, context); });
        return;
    }
    if (g_producer.generation != generation) g_producer = {generation, 0, {}, {}, false};
    const bool outermost = ++g_producer.depth == 1;
    if (outermost) {
        g_producer.sample = {};
        g_producer.path.reset();
        g_producer.tracked = false;
        g_producer.sample.producer_index = index;
    }
    timer.Aside([&] { original(owner, config, index, record, context); });
    if (g_producer.generation != generation) return;
    --g_producer.depth;
    if (!outermost || g_build_generation != generation) return;
    const DWORD error = GetLastError();
    auto& sample = g_producer.sample;
    sample.thread = GetCurrentThreadId();
    sample.tick = QpcTicks();
    sample.finished_ms = GetTickCount64();
    if (sample.builder_calls) sample.produced = decima::ReadProducedCamera(record);
    const auto match = MatchesOutput(sample);
    if (g_producer.path) RecordPath(*g_producer.path, sample, g_producer.tracked);
    {
        const std::lock_guard lock(g_lock);
        if (g_build_generation == generation) {
            sample.sequence = ++g_build_report.producers;
            if (match == true && g_dual.submitted() && g_dual.requested())
                if (const auto eyes = EyesToCome(sample)) TrackSurfaceSelectors(record, eyes->head, eyes->lens, g_pair.builders);
            if (g_head.Active(sample.finished_ms) && sample.pulse && sample.pulse == g_head.id() && match != true) {
                g_head.Cancel("the produced camera diverged from the native builder");
            }
            if (!match) ++g_build_report.unpaired;
            else if (*match) ++g_build_report.matched;
            else ++g_build_report.replaced;
            g_build_report.last = sample;
        }
    }
    SetLastError(error);
}

std::string PairCommand(const live::Host& host, std::string_view request) {
    const bool sample = request == "view pair sample", keep = request == "view pair keep";
    constexpr std::string_view kPulse = "view pair pulse", kScene = "view pair scene ";
    const bool pulse = request.starts_with(kPulse), scene = request.starts_with(kScene);
    // A run goes on for as long as it is kept, two seconds at a time. "soon" is for a renderer that has drawn pairs before.
    const bool run = request.starts_with("view pair run");
    const auto shot = scene ? ParseSceneRequest(request.substr(kScene.size()), DualViewTrial::kMaximumMs) : std::nullopt;
    const auto wanted = run ? std::optional(PairRequest{DualViewTrial::kKeepMs}) : shot ? std::optional(PairRequest{shot->kept ? DualViewTrial::kKeepMs : shot->duration_ms})
                      : pulse ? ParsePairRequest(request.substr((std::min)(request.size(), kPulse.size() + 1))) : std::nullopt;
    decima::EyeRecordBuilders builders{};
    SceneSites sites{};
    if (sample) {
        builders.set_from_frustum = reinterpret_cast<decima::CameraStateSetFromFrustum*>(
            Find(host, decima::stereo::kCameraStateSetFromFrustum));
        builders.record_from_camera = reinterpret_cast<decima::RecordFromCamera*>(Find(host, decima::stereo::kRecordFromCamera));
    }
    const char* tiles = nullptr;
    if ((pulse || run || scene) && host.stereo_frame) {
        sites = ResolveSceneSites(host);
        tiles = HookEyeTiles(host, g_dual_activity);
        HookEyeDlss(host);
    }
    PairTrial trial;
    DualViewTrial dual;
    CancelNote head_ended;
    std::string lens_gap;
    std::uint32_t wide_kept = 0;
    float wide_ratio = 0;
    std::optional<decima::RenderSettings> render_profile;
    std::optional<DualViewFrame> last_frame;
    std::optional<decima::RenderOutput> output;
    bool resumes = false;
    std::string_view why, block;
    {
        const std::lock_guard lock(g_lock);
        const auto now = GetTickCount64();
        g_dual.Ready(now);
        g_dual.WaitingForRestore(now);
        g_dual_activity = g_dual.requested() || g_dual.releasing();
        if (g_pair.state == "pending" && now >= g_pair.deadline) g_pair.state = "expired";
        const bool route = g_armed && (g_build_generation & 1U) && g_route && now - g_route->seen_ms <= HeadPulse::kFreshnessMs;
        if (sample) {
            if (!builders.set_from_frustum || !builders.record_from_camera) why = "native eye builders unavailable";
            else if (g_dual_activity) why = "the render pulse is running or restoring";
            else if (g_pair.state == "pending" || g_pair.state == "building") why = "pair already requested";
            else if (!route) why = "no matching single-view route";
            else g_pair = {"pending", now + 500, ++g_trial_id, builders};
        }
        if (request == "view pair off") {
            g_run_until = 0;
            if (!g_dual.requested()) g_scene.reset();  // whatever ended it was told
            g_dual.Cancel("stopped");
        }
        if (keep) {
            if (now >= g_run_until) why = "no run to keep";
            else {
                g_run_until = now + DualViewTrial::kKeepMs;
                g_dual.Keep(now);
            }
        }
        if (pulse || run || scene) {
            if (!wanted) why = scene ? "view pair scene kept, or MS [around] [METRES to the subject]" : "view pair pulse [milliseconds [half-width tangent]]";
            else if (!host.stereo_frame) why = "the host cannot confirm a stereo frame";
            else if (!HasSceneSites(sites)) why = "the first-person or menu sites are unavailable";
            else if (tiles) why = tiles;
            else if (!route || !PairSampleReady(scene)) {
                why = route ? "no valid sample for the original renderer profile" : "no matching single-view route";
                block = "sample";
            } else if (scene && CameraContextClear(sites)) why = "the picture is in the player's hands, so the game holds no camera";
            else if (shot && shot->kept && WantedScene() == SceneWay::Flat) why = kSceneOver;
            else {
                const bool soon = request == "view pair run soon" || (shot && shot->kept && g_dual.submitted());
                why = g_dual.Start(StartFrame(), g_pair.settings, g_pair.route->unjittered && g_route->unjittered, now,
                                   wanted->duration_ms, soon ? DualViewTrial::kResumeFrames : DualViewTrial::kWarmFrames, EyeScale(), run, run ? &block : nullptr);
                if (!block.empty() && now - g_pair.route->seen_ms > HeadPulse::kFreshnessMs) block = "sample";
                if (why.empty()) {
                    g_dual_half_width = wanted->half_width;
                    g_run_until = shot && !shot->kept ? 0 : now + wanted->duration_ms;
                    g_dual_sites = sites;
                    g_stereo_frame = host.stereo_frame;
                    BeginRun(shot ? std::optional(ViewOfShot(*shot)) : std::nullopt);
                }
            }
        }
        trial = g_pair;
        dual = g_dual;
        head_ended = g_head.ended();
        if (g_lens_gap_for == head_ended.count) lens_gap = g_lens_gap;  // an older loss is not what ended this one
        wide_kept = g_wide_kept;
        wide_ratio = g_wide_ratio;
        render_profile = g_last_profile;
        last_frame = g_last_frame;
        output = g_output;
        resumes = now < g_run_until;
    }
    core::Json reply;
    reply.Add("ok", why.empty()).Add("why", why);
    if (keep) return reply.Add("requested", dual.requested()).Text();
    if (run) reply.Add("stereo_block", block);
    // A camera retry can only help a fresh sample taken on a supported, fixed renderer profile.
    if (trial.state == "builder refused" && trial.tick > 0 && trial.route && GetTickCount64() < trial.deadline &&
        trial.settings && decima::StereoRenderSettings(*trial.settings)) reply.Add("retry_builder", true);
    const auto ended = DescribeEnd(head_ended, dual.ended(), lens_gap);
    const auto pulse_status = core::Json().Add("state", dual.state()).Add("requested", dual.requested()).Raw("output", DescribeOutput(output))
        .Add("warm", dual.warm()).Add("full_scale_frames", dual.settled()).Add("submitted_pairs", dual.submitted()).Add("dlss", dual.dlss()).Add("scale", dual.eye_scale()).Add("rescaled", dual.rescaled())
        .Add("resumes", resumes).Add("restoring", dual.releasing() && !dual.requested()).Add("restored", dual.restored())
        .Add("input", dual.requested() && dual.submitted() ? (dual.native_scale() ? "native" : "reduced") : "")
        .Raw("renderer", DescribeSettings(render_profile)).Raw("viewport", last_frame ? Numbers(last_frame->viewport) : "null").Text();
    return reply.Add("ended", ended)
        .Raw("wide_lens", core::Json().Add("samples_kept", wide_kept).Add("last_ratio", wide_ratio).Text()).Add("state", trial.state)
        .Raw("renderer", DescribeSettings(trial.settings)).Raw("pulse", pulse_status)
        .Add("sample", trial.sequence).Add("qpc_ticks", trial.tick).Add("flags", trial.flags)
        .Raw("left", DescribeEye(trial.left)).Raw("right", DescribeEye(trial.right)).Text();
}

void EndObservation(std::string_view why) {
    g_run_until = 0;
    g_dual.Cancel(why);
    g_dual.Observe({});
    g_route_issue = why;
    if (g_head.Active(GetTickCount64())) g_head.Cancel(why);
}

std::string BuildStatus() {
    BuildReport report;
    bool armed;
    {
        const std::lock_guard lock(g_lock);
        report = g_build_report;
        armed = (g_build_generation & 1U) != 0;
    }
    return Describe(report, armed);
}

const char* StartBuild(const live::Host& host) {
    void* producer = Find(host, decima::kViewRecordProducer);
    void* builder = Find(host, decima::stereo::kCameraStateSetFromFrustum);
    if (!producer || !builder) return "the camera producer or builder is unavailable in this build";
    if (!g_builder_hooked) g_builder_hooked = live::Hook<OnCameraState>::Set(host, builder);
    if (!g_builder_hooked) return "the camera builder hook was refused";
    if (!g_producer_hooked) g_producer_hooked = live::Hook<OnRecordProducer>::Set(host, producer);
    if (!g_producer_hooked) return "the camera producer hook was refused";
    const std::lock_guard lock(g_lock);
    if (!(g_build_generation & 1U)) {
        g_build_report = {};
        ++g_build_generation;
    }
    return nullptr;
}

std::string Status() {
    Report report;
    bool armed;
    {
        const std::lock_guard lock(g_lock);
        armed = g_armed;
        report = g_report;
    }
    return Describe(report, armed);
}

const char* HookConsumer(const live::Host& host) {
    if (g_hooked) return nullptr;
    void* target = Find(host, decima::stereo::kSourceSetConsumer);
    if (!target) return "SourceSetConsumer is unavailable in this build";
    if (!live::Hook<OnSourceSet>::Set(host, target)) return "the view hook was refused";
    g_hooked = true;
    return nullptr;
}

}  // namespace

std::optional<Construction> MainCamera(std::uint64_t now) {
    const std::lock_guard lock(g_lock);
    const auto& build = g_build_report.last;
    if (!(g_build_generation & 1U) || !build || build->producer_index != 0 ||
        now > build->finished_ms + HeadPulse::kFreshnessMs) return {};
    return build;
}

std::optional<decima::CameraLook> WantedLook(std::uint64_t now) {
    if (CurrentCameraUse() == CameraUse::Native) return {};
    const std::lock_guard lock(g_lock);
    const auto& build = g_build_report.last;
    if (!g_head.Ready(now) || !build || !build->neutral || now > build->finished_ms + HeadPulse::kFreshnessMs) return {};
    return LookOf(*build->neutral, g_head.Delta(now).value_or(core::Pose{}));
}

std::optional<TrackedHeadLease> ReadTrackedHeadLease(std::uint64_t now) {
    const std::lock_guard lock(g_lock);
    if (!g_head.TrackedInContext(now) || !decima::CameraFlagStillEnabled(g_head.service())) return {};
    return TrackedHeadLease{g_head.id(), g_head.service()};
}

std::optional<SceneRun> LastSceneRun() {
    const std::lock_guard lock(g_lock);
    if (!g_scene) return {};
    g_dual.Ready(GetTickCount64());
    return SceneRun{*g_scene, g_shot.scene && !g_shot.screen, g_shot.level.position, g_shot.level.axis_forward, g_shot.looks,
                    g_dual.requested(), g_dual.releasing(), g_dual.submitted(), g_dual.ended().why, g_dual_id, g_scene_frames};
}

bool PairHolds() noexcept { return g_dual_activity; }

ViewChanges TakeViewChanges() {
    const std::lock_guard lock(g_lock);
    return {g_profile_watch.Take(), g_main_view.Take(), g_startup_camera.Take()};
}

void SampleHeadContext() {
    if (g_dual_activity) SampleDualContext();
    if (!g_head.Requested()) return;
    SceneSites sites;
    std::uintptr_t service;
    std::uint64_t id;
    {
        const std::lock_guard lock(g_lock);
        if (!g_head.Active(GetTickCount64())) return;
        sites = g_scene_sites;
        service = g_head.service();
        id = g_head.id();
    }
    const DWORD error = GetLastError();
    bool flag = false;
    const char* lost = !CameraContextClear(sites) ? "a menu, a scene or another camera took the view" :
        decima::Camera(sites.setter, sites.getter, -1, 0, flag, &service) && flag ? nullptr : "the game's own first person is off";
    if (lost) { RejectHead(id, lost); } else {
        const std::lock_guard lock(g_lock);
        if (g_head.id() == id) g_head.Context(service, GetTickCount64());
    }
    SetLastError(error);
}

namespace {
#include "ds2/head_command.inl"
}  // namespace

bool ViewProbeCommand(const live::Host& host, std::string_view request, char* answer, std::size_t size) {
    if (request == "view pair" || request == "view pair sample" || request == "view pair pulse" ||
        request.starts_with("view pair pulse ") || request == "view pair off" || request == "view pair run" ||
        request == "view pair run soon" || request == "view pair keep" || request.starts_with("view pair scene ")) {
        const auto reply = PairCommand(host, request);
        std::snprintf(answer, size, "%s", reply.c_str());
        return true;
    }
    if (request == "head" || request.starts_with("head ")) return HeadCommand(host, request, answer, size);
    if (request != "view" && !request.starts_with("view ")) return false;
    const char* why = nullptr;
    const bool build = request == "view build" || request.starts_with("view build ");
    if (request == "view build start") {
        why = StartBuild(host);
    } else if (request == "view build stop") {
        const std::lock_guard lock(g_lock);
        if (g_build_generation & 1U) ++g_build_generation;
        g_route.reset();
        g_pair = {};
        EndObservation("camera construction observation stopped");
    } else if (request == "view start") {
        why = HookConsumer(host);
        if (g_hooked) {
            const std::lock_guard lock(g_lock);
            if (!g_armed) g_report = {};
            g_armed = true;
        }
    } else if (request == "view stop") {
        const std::lock_guard lock(g_lock);
        g_armed = false;
        g_route.reset();
        g_pair = {};
        EndObservation("view observation stopped");
    } else if (request != "view" && request != "view build") {
        why = "view [build] [start|stop]";
    }
    const std::string reply = why ? core::Json().Add("ok", false).Add("why", why).Text()
                                  : build ? BuildStatus() : Status();
    std::snprintf(answer, size, "%s", reply.c_str());
    return true;
}

void StartViewProbe(const live::Host& host) {
    if (host.stereo_frame && !HookConsumer(host)) g_give_back = host.stereo_frame;
}

void StopViewProbe() {
    g_give_back = nullptr;
    const std::lock_guard lock(g_lock);
    g_armed = false;
    g_report = {};
    g_hooked = false;
    if (g_build_generation & 1U) ++g_build_generation;
    g_build_report = {};
    g_builder_hooked = false;
    g_producer_hooked = false;
    ForgetEyeTiles();
    ForgetEyeDlss();
    g_head.Cancel("idle");
    g_pair = {};
    // The host releases its renderer lease before it stops the mod and after a failed render detour.
    g_dual = {};
    g_run_until = 0;
    g_scene.reset();
    g_shot = {};
    g_scene_frames = {};
    g_stand.Reset(), g_eyes.Reset();
    g_subject.Reset();
    g_last_pair.reset();
    g_dual_activity = false;
    g_stereo_frame = nullptr;
    g_last_frame.reset();
    g_last_profile.reset();
    g_route.reset();
    g_route_issue = "no renderer observation";
    g_head_route.reset();
    g_main_view = {};
    g_startup_camera = {};
    g_head_board = 0;
    g_applied = g_verified = g_last_verified = 0;
}

}  // namespace ds2
