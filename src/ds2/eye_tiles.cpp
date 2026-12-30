#include "ds2/eye_tiles.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

#include <windows.h>

#include "core/turns.h"
#include "decima/cull_history.h"
#include "decima/extra_grains.h"
#include "decima/haze.h"
#include "decima/head_view.h"
#include "decima/hidden_before.h"
#include "decima/interface_texture.h"
#include "decima/sun_shadows.h"
#include "decima/tile_view.h"
#include "decima/water_surface.h"
#include "ds2/cloud_reach.h"
#include "ds2/eye_clouds.h"
#include "ds2/eyes.h"
#include "ds2/find.h"
#include "ds2/hitch_log.h"
#include "ds2/leaf_sway.h"
#include "ds2/one_eye.h"
#include "ds2/qpc.h"
#include "ds2/subtitles.h"

namespace ds2 {
namespace {

using namespace decima::tiles;

const std::atomic<bool>* g_pair_active = nullptr;
FogVolumePass* g_fill_fog = nullptr;
const live::Host* g_host = nullptr;
const void* g_composite = nullptr;
const void* g_volume_getter = nullptr;  // where `SceneVolumeBlock` is: it says which object is the scene renderer
std::atomic<const std::byte*> g_renderer{nullptr};
std::atomic_flag g_sun_selection{}, g_alone_rays{};
decima::cull::SecondViewHistory g_history;
decima::hidden::FirstView g_first_view;  // the thread that sets a frame up alone
std::atomic<unsigned> g_lens_put_right{0};
bool g_hooked = false;  // only the command and the stop path touch this

bool PairActive() { return g_pair_active && *g_pair_active; }

namespace water = decima::water;

struct SurfaceStats {
    std::array<std::atomic<unsigned>, static_cast<unsigned>(water::Reason::Count)> reasons{};
    std::atomic<unsigned> jobs{}, used{}, planes{}, other{};
};
SurfaceStats g_surface;

void ReportWater(const char* when) {
    using Reason = water::Reason;
    const auto count = [](Reason reason) { return g_surface.reasons[static_cast<unsigned>(reason)].load(); };
    char summary[384];
    std::snprintf(summary, sizeof summary,
                  "water patches %s jobs=%u used=%u planes=%u outside=%u untracked=%u source=%u record=%u stamp=%u "
                  "camera=%u covered=%u matched=%u",
                  when, g_surface.jobs.load(), g_surface.used.load(), g_surface.planes.load(), g_surface.other.load(),
                  count(Reason::Untracked), count(Reason::Source), count(Reason::Record), count(Reason::Stamp),
                  count(Reason::Camera), count(Reason::Covered), count(Reason::Matched));
    g_host->log(summary);
}

// This is the CPU surface job. A private aperture stays in scope for its own synchronous coarse and fine tests.
// Neither the scheduler's persistent source set nor a plane written by the game is replaced.
void OnWaterSurface(live::Original<water::Prepare>& original, const void* job) {
    const DWORD before = GetLastError();
    const bool active = PairActive();
    DWORD after;
    bool first;
    {
        water::Surface surface(active ? job : nullptr);
        SetLastError(before);
        original(job);
        if (!active) return;
        after = GetLastError();
        ++g_surface.reasons[static_cast<unsigned>(surface.reason())];
        g_surface.planes += surface.applied();
        g_surface.other += surface.other();
        first = surface.applied() && ++g_surface.used == 1;
    }
    if (first) g_host->log("water patch planes cover the tracked stereo field");
    const unsigned jobs = ++g_surface.jobs;
    if (jobs == 64 || jobs == 320) ReportWater("sample");
    SetLastError(after);
}

void* OnWaterPlanes(live::Original<water::Clip>& original, void* planes, const void* frustum, const void* origin) {
    return original(planes, water::Surface::Frustum(frustum), origin);
}

namespace grains = decima::grains;
std::array<std::atomic<unsigned>, static_cast<std::size_t>(grains::Reason::Count)> g_grain_views{};
std::atomic<const void*> g_grain_counts{};  // what the draws of the grains are told by, while a pair is drawn
std::mutex g_grain_lock;
grains::Point g_grain_point{};

void ReportGrains(const char* when) {
    const auto count = [](grains::Reason reason) { return g_grain_views[static_cast<std::size_t>(reason)].load(); };
    char summary[192];
    std::snprintf(summary, sizeof summary, "grains of the extra picture, %s: first eye=%u untracked=%u record=%u stamp=%u build=%u", when,
                  count(grains::Reason::Lent), count(grains::Reason::Untracked), count(grains::Reason::Record), count(grains::Reason::Stamp),
                  count(grains::Reason::Built));
    g_host->log(summary);
}

// The picture they come from is the first eye's by the time the card gets there, so they are placed with that eye too. Both calls are of
// one frame and get the same view.
void OnGrainsPrepare(live::Original<grains::Prepare>& original, void* system, const void* view) {
    const DWORD error = GetLastError();
    const bool pair = PairActive();
    const grains::View first(view, pair);
    SetLastError(error);
    original(system, first.get());
    const DWORD after = GetLastError();
    const auto prepared = pair ? grains::ReadPrepared(system) : std::nullopt;
    if (prepared) {
        const std::lock_guard lock(g_grain_lock);
        g_grain_point = prepared->point;
    }
    g_grain_counts = prepared ? prepared->counts : nullptr;
    SetLastError(after);
}

// One size of a point serves every view of a frame, made from the shape of the first one's picture.
void OnCountedDraw(live::Original<grains::Draw>& original, void* gpu, std::uint32_t topology, void* vertices, void* indices, const void* counts,
                   std::uint32_t offset, std::uint64_t unused, std::uint8_t bound) {
    // `bound` says that the numbers of several things in one draw are there already: such a draw is left alone. The grains have none.
    if (bound || !counts || counts != g_grain_counts.load(std::memory_order_relaxed))
        return original(gpu, topology, vertices, indices, counts, offset, unused, bound);
    const DWORD error = GetLastError();
    const auto made = [] {
        const std::lock_guard lock(g_grain_lock);
        return g_grain_point;
    }();
    const grains::DrawPoint point(gpu, made);
    SetLastError(error);
    original(gpu, topology, vertices, indices, counts, offset, unused, bound);
}

void OnGrainsMake(live::Original<grains::Make>& original, void* system, void* gpu, const void* view, void* second) {
    const DWORD error = GetLastError();
    const bool pair = PairActive();
    const grains::View first(view, pair);
    SetLastError(error);
    original(system, gpu, first.get(), second);
    if (!pair) return;
    const DWORD after = GetLastError();
    if (const auto count = ++g_grain_views[static_cast<std::size_t>(first.reason())]; count == 300) ReportGrains("sample");
    SetLastError(after);
}

namespace haze = decima::haze;
std::atomic<unsigned> g_weather_epoch{0};
thread_local haze::WeatherPair g_weather;

// Both eyes run the native pass. Only a proven second use of the same elapsed time
// receives a private view with that interval already consumed by its sibling.
void OnUpdateWeather(live::Original<haze::UpdateWeather>& original, void* state, void* gpu, const void* context,
                     const void* constants) {
    const auto saved = GetLastError();
    const auto epoch = g_weather_epoch.load();
    const auto* renderer = g_renderer.load();
    const auto* frame = PairActive() && renderer ? haze::FrameCounter(GetModuleHandleW(nullptr)) : nullptr;
    const auto step = frame ? haze::WeatherStepOf(renderer, context, state, frame) : std::nullopt;
    const auto before = step ? haze::WeatherPhaseOf(state) : std::nullopt;
    if (!before) {
        g_weather.Forget();
        SetLastError(saved);
        return original(state, gpu, context, constants);
    }
    haze::WeatherView copy;
    const bool shared = g_weather.Share(*step, *before, epoch, frame, copy) &&
                        g_renderer.load() == renderer && g_weather_epoch.load() == epoch && PairActive();
    SetLastError(saved);
    original(state, gpu, shared ? copy.bytes.data() : context, constants);
    if (step->eye == 0) {
        const auto returned = GetLastError();
        if (const auto after = haze::WeatherPhaseOf(state)) g_weather.Advanced(*step, *before, *after, epoch);
        SetLastError(returned);
    }
}

void OnBuildSun(live::Original<decima::sun::Build>& original, const void* record, const void* frustum, const void* count,
                const void* settings, const void* light, void* cache) {
    decima::EyeRecord copy;
    if (PairActive()) {
        const DWORD error = GetLastError();
        if (const auto* selection = decima::sun::Select(record, frustum, cache, copy)) {
            frustum = selection;
            if (!g_sun_selection.test_and_set()) g_host->log("sun selection covers the stereo field");
        }
        SetLastError(error);
    }
    original(record, frustum, count, settings, light, cache);
}

void OnSunSample(live::Original<decima::sun::Sample>& original, void* upload, const void* samples, const void* texture,
                 void* a4, void* a5, void* a6, void* a7, std::int32_t pass, const void* receiver) {
    decima::sun::Input copy;
    if (PairActive()) {
        const DWORD error = GetLastError();
        if (decima::sun::ForEye(samples, texture, receiver, copy)) samples = copy.bytes.data();
        SetLastError(error);
    }
    original(upload, samples, texture, a4, a5, a6, a7, pass, receiver);
}

void OnShader(live::Original<UploadShaderConstants>& original, void* shader, std::uint64_t handle,
              const void* data, std::uint32_t size) {
    OcclusionBlock copy;
    if (size == sizeof(copy) && PairActive() && MatchOcclusion(data, copy)) data = copy.bytes.data();
    original(shader, handle, data, size);
}

void OnUploadView(live::Original<UploadViewBlock>& original, const void* block, void* gpu) {
    ViewBlock copy;
    if (!PairActive() || !CorrectEyeUpload(block, copy)) return original(block, gpu);
    original(copy.bytes.data(), gpu);
}

void* OnToneMapParameters(live::Original<ToneMapParameters>& original, void* parameters, void* arg2, void* arg3, void* arg4,
                          void* arg5, void* arg6, void* arg7, void* arg8, void* arg9) {
    HookTimer timer(Timed::ToneMap);
    void* result = timer.Aside([&] { return original(parameters, arg2, arg3, arg4, arg5, arg6, arg7, arg8, arg9); });
    if (PairActive()) SampleWhereDrawn(parameters);
    return result;
}

void OnViewContext(live::Original<ViewContextFromRecord>& original, void* context, void* arg2, const void* record, const void* rect,
                   void* arg5, void* arg6, void* arg7, void* arg8, void* arg9, void* arg10) {
    HookTimer timer(Timed::ViewContext);
    timer.Aside([&] { original(context, arg2, record, rect, arg5, arg6, arg7, arg8, arg9, arg10); });
    if (PairActive()) {
        const auto* renderer = decima::cull::RendererOf(g_volume_getter, context, record);
        if (renderer) g_renderer = renderer;
        if (PrepareEye(context, record, renderer) && IsAlone(record) && !g_alone_rays.test_and_set())
            g_host->log("an eye drawn alone sees along its own rays");
    }
}

// The second eye's trees come out as noise because the game never made it the history of its instance culling that the first eye
// has. Before its cull work, the game is asked to keep it, once: its own refresh then makes the buffer and the arrays, and they last.
char OnCullGpu(live::Original<decima::cull::GpuCullWork>& original, void* system, void* state, void* arg3, void* arg4, void* object,
               void* header, void* arg7, void* arg8) {
    HookTimer timer(Timed::CullHistory);
    const auto asked = PairActive() ? g_history.Before(g_renderer, system, object, state, header) : std::nullopt;
    const auto from = asked ? QpcTicks() : 0;
    const char ran = timer.Aside([&] { return original(system, state, arg3, arg4, object, header, arg7, arg8); });
    if (asked) {
        NoteCullRefresh(from, QpcTicks());
        if (asked->history) {
            char line[160];
            std::snprintf(line, sizeof line, "the second eye's history was of %u groups, this scene has %u: asked the game to refresh it",
                          static_cast<unsigned>(asked->cells), static_cast<unsigned>(asked->first_cells));
            g_host->log(line);
        }
        if (g_history.After(*asked, system, state, header)) g_host->log("the second eye's instance culling keeps its history now");
        else g_host->log("the second eye's instance culling did not take its history as expected: nothing more is written until the mod starts again");
    }
    return ran;
}

// Which things are hidden is tested against a picture that the first view left in the frame before. At a change between two eyes and one the
// record says another lens for that view than it had. Unseen in the game (decima/hidden_before.h).
void OnCullObject(live::Original<decima::hidden::Build>& original, void* object, std::uint32_t flags, const void* record, const void* selector,
                  const void* extra) {
    HookTimer timer(Timed::CullHistory);
    decima::EyeRecord copy;
    const auto* renderer = g_renderer.load();
    if (renderer && object == renderer + decima::cull::kCullObject) {
        if (!PairActive()) g_first_view.Reset();
        else if (const void* saw = g_first_view.Of(record, copy, renderer); saw != record && one_eye::KnowsWhatHid()) {
            record = saw;
            if (!g_lens_put_right++) g_host->log("what is hidden is tested with the lens that the first eye had");
        }
    }
    timer.Aside([&] { original(object, flags, record, selector, extra); });
}

// The pass leaves its numbers in its shaders until it sends the work off, not in the list it records into. The game fills the
// right eye's volume in a job of its own, which can run while OnColorize fills the left one's on another thread. One of the
// eyes would then be filled with the other's view for a frame: the glow of the sun twice as wide or half as wide, a blink.
std::atomic_flag g_fog_turn{};
std::atomic_flag g_fog_met{};

void OnFogVolume(live::Original<FogVolumePass>& original, void* fog, void* gpu, const void* context) {
    const core::Turn turn(g_fog_turn, std::chrono::milliseconds(5));
    if (turn.waited() && !g_fog_met.test_and_set()) g_host->log("the fog of the two eyes met: they take turns");
    original(fog, gpu, context);
}

// The left eye would get the fog of the right one, with the shapes of what the right one sees cut into its sky. The right
// eye has been painted by now, so the volume is free to be filled again for the left.
void* OnColorize(live::Original<ColorizePass>& original, void* arg1, void* gpu, void* arg3, void* arg4, void* arg5, void* arg6,
                 void* arg7, void* arg8, void* arg9, void* arg10, void* arg11, void* arg12, void* arg13, void* arg14, void* arg15,
                 const void* context, void* arg17, void* arg18, void* arg19) {
    HookTimer timer(Timed::Colorize);  // the fog filled again for the left eye is the mod's doing: it counts
    std::optional<LeftEyeClouds> clouds;  // puts the pictures back when the pass is over
    if (PairActive()) {
        const auto frame = decima::RenderFrame(g_composite);
        if (!IsSecondEye(context)) {
            NoteWideEye(context, frame);
        } else {
            if (void* fog = Fog(GetModuleHandleW(nullptr))) {
                const SizeOfTarget whole(context, arg3);
                g_fill_fog(fog, gpu, context);
            }
            clouds.emplace(*g_host, gpu, context, arg3, arg6, arg7, frame);
        }
    } else {
        ForgetWideEye();
    }
    return timer.Aside([&] {
        return original(arg1, gpu, arg3, arg4, arg5, arg6, arg7, arg8, arg9, arg10, arg11, arg12, arg13, arg14, arg15, context, arg17,
                        arg18, arg19);
    });
}

// Both eyes blend their haze with one history, so the first would take in what the second drew a frame before. The first
// takes none now, as the second already did. Read in the file, not yet seen in the game.
void OnHazeBlend(live::Original<decima::haze::Blend>& original, void* state, void* gpu, const void* context, void* volume,
                 void* light) {
    HookTimer timer(Timed::HazeBlend);
    if (PairActive()) decima::haze::ForgetOtherEye(state, context, decima::haze::FrameCounter(GetModuleHandleW(nullptr)));
    timer.Aside([&] { original(state, gpu, context, volume, light); });
}

// The eyes focus by themselves, and the blur of the right tile would read outside its picture. Not answering leaves both
// flags as the caller cleared them.
void OnDepthOfField(live::Original<DepthOfFieldSetup>& original, void* post, const void* context, void* arg3, void* arg4,
                    void* arg5, void* arg6, void* far_blur, void* near_blur) {
    if (!PairActive()) original(post, context, arg3, arg4, arg5, arg6, far_blur, near_blur);
}

// One interface across both tiles would give each eye half of it. Its subtitles go to a panel of their own.
void OnInterface(live::Original<InterfaceComposite>& original, void* renderer, void* gpu, void* scene, const void* texture,
                 std::int32_t mode, const float* scale, std::int32_t aa, bool flag) {
    HookTimer timer(Timed::Interface);
    const void* empty = PairActive() ? EmptyInterface(renderer) : nullptr;
    if (empty) OfferInterface(texture);
    timer.Aside([&] { original(renderer, gpu, scene, empty ? empty : texture, mode, scale, aa, flag); });
}

}  // namespace

void TrackSurfaceSelectors(const void* record, const decima::ViewFrustum& head, const EyeLens& lens, const decima::EyeRecordBuilders& builders) {
    const auto moved = lens.from ? decima::TransformView(head, *lens.from) : std::nullopt;
    const auto& centre = moved ? *moved : head;
    decima::sun::Track(record, centre, lens.fields, lens.separation);
    water::Track(record, centre, lens.fields, lens.separation);
    if (const auto first = FirstEyeOf(head, lens)) grains::Track(record, *first, builders);
    else grains::Reset();
}

const char* HookEyeTiles(const live::Host& host, const std::atomic<bool>& pair_active) {
    if (g_hooked) return nullptr;
    std::array<void*, std::size(kSignatures)> places;
    for (std::size_t i = 0; i < places.size(); ++i) {
        places[i] = Find(host, kSignatures[i]);
        if (!places[i]) return "a screen pass is unavailable in this build";
    }
    g_host = &host;
    g_composite = places[5];
    g_pair_active = &pair_active;
    g_fill_fog = reinterpret_cast<FogVolumePass*>(places[3]);
    g_hooked = live::Hook<OnToneMapParameters>::Set(host, places[0]) && live::Hook<OnViewContext>::Set(host, places[1]) &&
               live::Hook<OnColorize>::Set(host, places[2]) && live::Hook<OnDepthOfField>::Set(host, places[4]) &&
               live::Hook<OnInterface>::Set(host, places[5]) && live::Hook<OnUploadView>::Set(host, places[6]);
    if (!g_hooked) return "a screen pass hook was refused";
    void* sun_sample = Find(host, decima::sun::kSample);
    const bool listening = sun_sample && live::Hook<OnSunSample>::Set(host, sun_sample);
    decima::sun::Listen(listening);
    if (!listening) host.log("sun shadows keep the original camera");
    void* sun_build = Find(host, decima::sun::kBuild);
    if (!sun_build || !live::Hook<OnBuildSun>::Set(host, sun_build)) host.log("sun selection keeps the original field");
    void* shader = Find(host, kOcclusion);
    if (!shader || !live::Hook<OnShader>::Set(host, shader)) host.log("ambient occlusion assumes a centred view");
    if (!live::Hook<OnFogVolume>::Set(host, places[3])) host.log("the fog of the two eyes does not take turns: the sky may blink");
    HookCloudReach(host, pair_active);
    if (!HookLeafSway(host, pair_active)) host.log("some plants stand still in the second eye");
    // The haze of each eye is not yet seen in the game: without it the pair is drawn as before, with the haze shared.
    void* blend = Find(host, decima::haze::kBlend);
    if (!blend || !live::Hook<OnHazeBlend>::Set(host, blend)) host.log("the haze blend is not hooked: both eyes share one haze");
    // Seen running, not needed to draw: without the cull work the second eye keeps its noise trees.
    g_volume_getter = Find(host, decima::cull::kSignatures[1]);
    void* cull = Find(host, decima::cull::kSignatures[0]);
    if (!g_volume_getter || !cull || !live::Hook<OnCullGpu>::Set(host, cull)) host.log("the instance culling is not hooked: the second eye's trees stay noise");
    void* object = Find(host, decima::hidden::kBuild);
    if (!object || !live::Hook<OnCullObject>::Set(host, object)) host.log("the culling object is not hooked: far things may be missing for a frame when one eye becomes two");
    void* weather = Find(host, haze::kUpdateWeather);
    if (!weather || !live::Hook<OnUpdateWeather>::Set(host, weather)) host.log("the fog weather update is not hooked");
    void* surface = Find(host, water::kPrepare);
    void* clip = Find(host, water::kClip);
    if (!surface || !clip || !live::Hook<OnWaterPlanes>::Set(host, clip) || !live::Hook<OnWaterSurface>::Set(host, surface))
        host.log("water patch selection keeps the native field");
    void* prepare = Find(host, grains::kPrepare);
    void* make = Find(host, grains::kMake);
    if (!prepare || !make || !live::Hook<OnGrainsPrepare>::Set(host, prepare) || !live::Hook<OnGrainsMake>::Set(host, make))
        host.log("the grains of the extra picture keep the native field: what they form may go along with the head");
    void* counted = Find(host, grains::kDraw);
    if (!counted || !live::Hook<OnCountedDraw>::Set(host, counted)) host.log("the grains of the extra picture stay narrower in the left eye");
    return nullptr;
}

void ForgetEyeTiles() {
    g_hooked = false;
    ForgetWideEye();
    decima::sun::Listen(false);
    decima::sun::Reset();
    g_sun_selection.clear();
    g_alone_rays.clear();
    g_fog_turn.clear();
    g_fog_met.clear();
    water::Reset();
    if (g_surface.jobs.load()) ReportWater("final");
    for (auto& reason : g_surface.reasons) reason = 0;
    g_surface.jobs = g_surface.used = g_surface.planes = g_surface.other = 0;
    grains::Reset();
    g_grain_counts = nullptr;
    if (std::ranges::any_of(g_grain_views, [](const auto& count) { return count.load() != 0; })) ReportGrains("final");
    for (auto& count : g_grain_views) count = 0;
    g_renderer = nullptr;
    ++g_weather_epoch;
    g_history.Reset();
    g_first_view.Reset();
    if (const auto times = g_lens_put_right.exchange(0)) g_host->log(("the first eye's lens before was put right " + std::to_string(times) + " times").c_str());
    ResetEyeRays();
}

}  // namespace ds2
