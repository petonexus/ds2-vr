// The run of pairs: what it has to find before each pair, how it begins, and how it comes back after a screen. Included after the state
// of view_probe.cpp. There are two kinds: his own first person, and the camera that the game holds for a terminal or a scene, whose
// pairs go to the big screen or stand all around him.

// What the pair of now shows of a scene, and from where. The thread that draws writes it, under g_lock.
struct SceneShot {
    bool scene = false, screen = false;  // whether it is one of a scene, and whether it is for the big screen
    std::uint64_t head = 0;
    float light = 1;
    decima::ViewFrustum level{};  // all around: the eyes of a head that looks straight ahead
    std::array<float, 3> looks{};  // where this head looked
    SceneWay seen = SceneWay::Flat;
    std::array<double, 3> camera{}, eyes{};  // the film's, and his own with his lean
    bool cut = false, restart = false;
} g_shot;
SceneFrames g_scene_frames;
SceneStand g_stand;
SceneEyes g_eyes;
SceneSubject g_subject;

bool CameraContextClear(const SceneSites& sites) {
    return CurrentCameraUse() != CameraUse::Native && InHisHands(sites.menu_ui, sites.menu_update);
}

// The run of now is from the camera that the game holds. Under g_lock.
bool SceneRuns() { return g_scene && g_dual.requested(); }

MainViewWatch g_main_view;
StartupCamera g_startup_camera;

bool AcceptMainView(const std::optional<decima::ViewFrustum>& native, std::uint64_t now) {
    MainViewSample sample{native.has_value(), g_route ? std::optional{now - g_route->seen_ms} : std::nullopt,
                          g_head_route ? std::optional{GetCurrentThreadId() == g_head_route->frame.thread} : std::nullopt,
                          g_producer.sample.producer_index, g_dual.requested() ? std::optional{g_dual.submitted()} : std::nullopt};
    if (sample.Available()) return true;
    const bool first = g_dual_id == 1 && !g_scene && !g_head_board && g_route && g_head_route && native &&
                       g_last_verified && g_route->frame.sequence == g_last_verified && g_route->frame.head == ViewHead::Tracked &&
                       SameLens(*native, g_head_route->frustum) && g_dual_service == g_head.service() &&
                       !AnotherCamera() && !CurrentBoardVisit() && CameraContextClear(g_scene_sites);
    sample.startup = g_startup_camera.Reject(g_head, sample, g_dual, now, first);
    return g_main_view.Accept(sample);
}

// His own kind has been seen in first person, since the game's thread sampled it. A held camera has nothing to wait for.
bool RunKnown() { return SceneRuns() || g_dual_service; }

// Whether that camera is still there: for his own, first person and no menu, seen lately. For the other, that the scene lasts, or that
// the picture has not gone back into his hands.
bool RunHasCamera(std::uint64_t now) {
    if (SceneRuns()) return g_scene->kept ? WantedScene() != SceneWay::Flat : !CameraContextClear(g_dual_sites);
    return CameraContextClear(g_dual_sites) &&
           (!g_dual_service || (now - g_dual_context_at <= HeadPulse::kFreshnessMs && decima::CameraFlagStillEnabled(g_dual_service)));
}

std::string_view LostCamera() {
    return !SceneRuns() ? "first person or the clear menu could not be confirmed" : g_scene->kept ? kSceneOver : "the game gave its camera back";
}

struct EyesAt {
    decima::ViewFrustum head;
    EyeLens lens;
};
// All around him: his head and the headset's lens, from where he stands. Nothing shows that the shot had cut away in front, nor the hair that
// hangs right before the eyes of his own body: it stood there from 5 cm on, and was gone from the film's own near plane (S061, trial 001).
std::optional<EyesAt> EyesAround(const decima::ViewFrustum& level, const std::optional<SceneHead>& head) {
    const auto view = decima::TrackHead(level, head ? head->pose : core::Pose{});
    auto lens = CurrentEyeLens(head ? head->serial : 0);
    if (!view || !lens) return {};
    lens->own_near = true;
    return EyesAt{*view, *lens};
}

// Across a cut of the shot, and to another place, nothing leads from one frame to the next.
std::optional<decima::EyeRecords> EyesOfScene(const void* source, const Route& route) {
    const auto now = GetTickCount64();
    const bool cut = decima::CutRequested(source) != 0;
    const auto way = g_scene->kept ? WantedScene() : g_scene->way;
    if (way != SceneWay::Eyes) g_eyes.Reset();
    const auto his = way == SceneWay::Eyes ? g_eyes.Follow(route.frustum, LastSceneBody(), cut, now) : std::nullopt;
    const bool around = !his && (way == SceneWay::Around || way == SceneWay::Eyes);  // without him in it a scene is all around him
    if (!around) g_stand.Reset();
    const auto seen = his ? *his : around ? g_stand.Follow(route.frustum, cut, now)
                                          : SceneStand::Seen{.way = SceneWay::Window, .view = route.frustum, .moved = cut};
    if (g_scene->kept) g_scene->subject = g_subject.Follow(SceneFocus(), cut, now);
    const bool screen = seen.way == SceneWay::Window;
    const auto* last = g_last_pair && !seen.moved && g_shot.scene && g_shot.screen == screen ? &*g_last_pair : nullptr;
    if (!last) RestartEyeDlss();  // or the place before would shine through this one
    if (screen) {
        g_shot = {.scene = true, .screen = true, .looks = route.frustum.axis_forward, .seen = seen.way,
                  .camera = route.frustum.position, .eyes = seen.view.position, .cut = cut, .restart = !last};
        return MakeSceneEyes(source, route.frustum, SceneLens(route.frustum, *g_scene), g_pair.builders, last);
    }
    const auto head = LastSceneHead();
    const auto eyes = EyesAround(seen.view, head);
    if (!eyes) return {};
    g_shot = {.scene = true, .head = head ? head->serial : 0, .light = seen.light, .level = seen.view, .looks = eyes->head.axis_forward,
              .seen = seen.way, .camera = route.frustum.position, .eyes = eyes->head.position, .cut = cut, .restart = !last};
    const auto& rect = route.frame.viewport;
    return MakeSceneEyes(source, eyes->head, eyes->lens, g_pair.builders, last, rect[2] - rect[0]);
}

// What the picture that goes out now shows him from, for his own body in it. A pair that was made and refused says nothing: the game's own
// picture went out in its place, and for up to 250 ms he had no head in it (R41-52 of the review of 26 December 2026).
void TellShot(bool pair) {
    static bool told = false;
    if (pair && g_shot.scene) NoteSceneView(g_shot.seen, g_shot.camera, g_shot.eyes);
    else if (told) NoteOwnView();
    told = pair && g_shot.scene;
}

std::optional<decima::EyeRecords> EyesOfRun(const void* source, const Route& route) {
    if (SceneRuns()) return EyesOfScene(source, route);
    g_shot = {};
    const auto* last = g_last_pair ? &*g_last_pair : nullptr;
    return MakeEyes(source, route.frustum, g_pair.builders, route.frame.viewport, g_dual_half_width, last,
                    g_producer.sample.pulse ? g_producer.sample.head : 0);
}

// From where and through which lens the pair to come will see, for what the game prepares with its single view. Under g_lock.
std::optional<EyesAt> EyesToCome(const Construction& sample) {
    const auto& camera = sample.built->frustum;
    if (SceneRuns()) return g_shot.scene && !g_shot.screen ? EyesAround(g_shot.level, LastSceneHead()) : EyesAt{camera, SceneLens(camera, *g_scene)};
    const auto lens = sample.head ? CurrentEyeLens(sample.head) : std::nullopt;
    return lens ? std::optional(EyesAt{camera, *lens}) : std::nullopt;
}

// The name of the head that a picture of a scene all around him was drawn with. The other pictures are left as they are.
void NameSceneHead(core::PictureHead& head, const SceneShot& shot) {
    if (!shot.scene || shot.screen) return;
    head.serial = shot.head;
    head.miss = core::PictureHead(shot.head).miss;
    head.pose_lease = shot.head ? SceneHead::kLease : 0;
    head.light = shot.light;
}

// With his eyes as the headset has them, and the screen as wide as the session makes it for this picture.
SceneView ViewOfShot(const SceneRequest& shot) {
    const auto& rect = g_pair.route->frame.viewport;
    const auto lens = CurrentEyeLens();
    return {shot.subject, std::clamp(lens ? lens->separation : 0.064f, 0.055f, 0.075f),
            core::ScreenWidth(static_cast<float>(rect[2] - rect[0]) / static_cast<float>(rect[3] - rect[1])), shot.way, shot.kept};
}

// The first sample precedes HookEyeDlss. Check the backend only once it has been installed.
DualViewFrame StartFrame() {
    auto frame = g_pair.route->frame;
    if (g_pair.settings && decima::ScaledPico(*g_pair.settings) &&
        (!g_pair.pico || !CanReplacePico(*g_pair.pico))) frame.pico_output = {};
    return frame;
}

// Recheck the sample on the render thread before changing any graphics options.
void BeginProfile() {
    if (g_last_profile == g_dual.original_profile()) {
        if (!decima::ScaledPico(*g_last_profile)) {
            if (FitsNativeInput(g_pair.route->frame.viewport, g_last_profile->scale)) return AskForDlss();
        } else if (g_pair.pico && g_pair.route->frame.pico_output == ConfirmedRenderSize() && ReplacePico(*g_pair.pico)) return;
    }
    if (g_pair.pico) ForgetPicoInput(&*g_pair.pico);
    g_pair.state = "route lost";  // a new sample even if the camera stayed on the same route
    g_dual.Cancel("the original renderer profile changed");
}

void BeginRun(const std::optional<SceneView>& scene = {}) {
    g_scene = scene;
    g_scene_frames = {};
    g_shot = {};
    g_stand.Reset(), g_eyes.Reset();
    g_subject.Reset();
    ++g_dual_id;
    g_dual_service = 0;
    g_dual_context_at = 0;
    g_last_pair.reset();
    g_last_profile = g_pair.settings;
    g_last_frame = g_route->frame;
    g_dual_activity = true;
}

// Under g_lock. The renderer may have acquired the profile since the last keep, or the run may have changed.
// Only stop an unleased first-person request. The ordinary path still has to sample, warm up and confirm both eyes.
constexpr std::string_view kRetryPair = "view pair retry ";
std::string KeepPair(std::string_view request, std::uint64_t now) {
    const bool active = now < g_run_until;
    const bool cold = active && !g_scene && g_dual_id && g_dual.Cold();
    core::Json reply;
    if (request.starts_with(kRetryPair)) {
        if (!cold || request.substr(kRetryPair.size()) != std::to_string(g_dual_id) || !CameraContextClear(g_dual_sites))
            return reply.Add("ok", false).Add("why", "no matching first-person run waiting for the renderer").Text();
        g_run_until = 0;
        g_dual.Cancel("waiting for a new first-person sample");
        g_dual_activity = false;
        g_pair = {};
        return reply.Add("ok", true).Text();
    }
    if (active) {
        g_run_until = now + DualViewTrial::kKeepMs;
        g_dual.Keep(now);
    }
    if (cold) reply.Add("cold_run", std::to_string(g_dual_id));
    else if (active && !g_scene && g_dual.headset() && g_dual.requested() && g_dual.leased())
        reply.Add("pair_phase", g_dual.submitted() ? "submitted" : "acquired");
    return reply.Add("ok", active).Add("why", active ? "" : "no run to keep").Add("requested", g_dual.requested()).Text();
}

void ResumeRun(std::uint64_t now) {
    if (now >= g_run_until || g_scene || g_dual.requested() || g_dual.releasing() || !g_route || !g_pair.route) return;
    if (g_dual.submitted() && !g_dual.restored()) {
        g_run_until = 0;  // the renderer did not return to its own profile, so leave it alone
        return;
    }
    if (PairSampleReady() && CameraContextClear(g_dual_sites) &&
        g_dual.Start(StartFrame(), g_pair.settings, g_pair.route->unjittered && g_route->unjittered, now,
                     g_run_until - now, DualViewTrial::kResumeFrames, EyeScale(), g_dual.headset()).empty()) BeginRun();
}

void SampleDualContext() {
    SceneSites sites;
    std::uintptr_t service;
    std::uint64_t id;
    {
        const std::lock_guard lock(g_lock);
        if (!g_dual.Ready(GetTickCount64()) || SceneRuns()) return;
        sites = g_dual_sites;
        service = g_dual_service;
        id = g_dual_id;
    }
    const DWORD error = GetLastError();
    bool enabled = false;
    const bool clear = CameraContextClear(sites) &&
                       decima::Camera(sites.setter, sites.getter, -1, 0, enabled, &service) && enabled;
    {
        const std::lock_guard lock(g_lock);
        const auto now = GetTickCount64();
        if (g_dual_id == id && g_dual.Ready(now)) {
            if (!clear) g_dual.Cancel("first person or the clear menu could not be confirmed");
            else {
                g_dual_service = service;
                g_dual_context_at = now;
            }
        }
    }
    SetLastError(error);
}
