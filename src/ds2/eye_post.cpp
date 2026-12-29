#include "ds2/eye_post.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <utility>

#include "core/json.h"
#include "decima/camera_shake.h"
#include "decima/last_bloom.h"
#include "decima/mip_bias.h"
#include "decima/post_effects.h"
#include "decima/tile_view.h"
#include "ds2/eyes.h"
#include "ds2/find.h"

namespace ds2 {
namespace {

std::atomic<std::uint32_t*> g_mask_at{nullptr};
std::atomic<void* const*> g_service{nullptr};
std::atomic<std::uint8_t*> g_flares_at{nullptr};
std::atomic<bool> g_pair{false};
decima::post::Flat g_flat;  // the seven bits and the flares byte as the game had them last without a pair: frame thread and stop
std::atomic<std::uint64_t> g_shakes_held{0}, g_dirt_held{0};
std::atomic<std::uint64_t> g_traces_held{0}, g_bloom_tiles{0}, g_bloom_captures{0};
std::array<std::atomic<std::uint64_t>, 3> g_last_blooms{};  // by decima::bloom::Found
std::atomic<bool> g_capture_hooked{false};
std::atomic<bool> g_shake_hooked{false}, g_bloom_hooked{false}, g_curve_hooked{false}, g_glow_hooked{false};
std::atomic<std::uint64_t> g_curves_softened{0};
// own.glow 0: bright lights glow less with one drawn eye, and for a third of a second after both come back, as until R41.
std::atomic<const std::atomic<double>*> g_own_glow{nullptr};
std::atomic<decima::bloom::SetNumbers*> g_tell_glow{nullptr};
decima::bloom::Memory g_glows;
thread_local std::optional<decima::bloom::Place> g_last_bloom;  // while the pass that lays one over the other is being recorded
std::atomic<const float*> g_game_bias{nullptr};
std::atomic<float*> g_extra_bias{nullptr};

decima::post::Sites Sites() { return {g_mask_at.load(), g_service.load(), g_flares_at.load()}; }
decima::mip::Biases Biases() { return {g_game_bias.load(), g_extra_bias.load()}; }

bool PairShown() { return GameEyes().Showing(GetTickCount64()) != Drawn::Flat; }

void OnTrace(live::Original<decima::post::Trace>& original, void* job, std::uint8_t on, void* gpu,
             const void* main, const void* view, void* lighting) {
    const auto wanted = decima::post::TraceForView(PairShown() && decima::tiles::IsFirstEye(main), on, main, view);
    if (on != wanted) g_traces_held.fetch_add(1, std::memory_order_relaxed);
    original(job, wanted, gpu, main, view, lighting);
}

// While a pair is drawn the shake is answered with no shake, and the game is not asked.
void OnShake(live::Original<decima::shake::Evaluate>& original, void* unused, std::uint32_t layer, const float* forward,
             const double* position, float multiplier, float* matrix, float* lens, char follower) {
    if (PairShown()) {
        decima::shake::NoShake(matrix, lens);
        g_shakes_held.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    original(unused, layer, forward, position, multiplier, matrix, lens, follower);
}

void OnCapture(live::Original<decima::tiles::CaptureBloom>& original, void* node, const void* settings, const void* record) {
    decima::EyeRecord copy;
    const bool right = g_bloom_hooked && PairShown() && decima::tiles::CaptureTile(record, copy);
    if (right) g_bloom_captures.fetch_add(1, std::memory_order_relaxed);
    original(node, settings, right ? copy.bytes.data() : record);
}

// The numbers of this pass are set right just before it runs, by the call below.
void OnLayBloom(live::Original<decima::bloom::Lay>& original, void* pass, const void* target, const void* now, const void* last, const void* record) {
    g_last_bloom.reset();
    if (PairShown()) {
        decima::bloom::Place place;
        const auto found = g_glows.Look(pass, target, record, place);
        const auto* glow = g_own_glow.load();
        g_last_blooms[static_cast<std::size_t>(found)].fetch_add(1, std::memory_order_relaxed);
        if (found == decima::bloom::Found::Told && (!glow || *glow != 0)) g_last_bloom = place;
    }
    original(pass, target, now, last, record);
    g_last_bloom.reset();
}

void OnRunPass(live::Original<decima::bloom::RunPass>& original, void* pass, const void* rect, const void* target, int shader, const void* part) {
    if (const auto place = std::exchange(g_last_bloom, std::nullopt)) decima::bloom::Tell(g_tell_glow, pass, *place);
    original(pass, rect, target, shader, part);
}

// While a pair is drawn the bloom runs without its lens dirt.
void OnBloom(live::Original<decima::post::Bloom>& original, void* node, void* unused, void* bloom, void* record, void* queue) {
    if (!PairShown()) {
        original(node, unused, bloom, record, queue);
        return;
    }
    decima::post::NoDirt dirt(bloom);
    if (dirt.held()) g_dirt_held.fetch_add(1, std::memory_order_relaxed);
    decima::EyeRecord copy;
    const bool use_tile = g_capture_hooked && decima::tiles::RightBloom(record, copy);
    if (use_tile) g_bloom_tiles.fetch_add(1, std::memory_order_relaxed);
    original(node, unused, bloom, use_tile ? copy.bytes.data() : record, queue);
}

// Both eyes read the one curve that the game builds here, once a frame.
void OnBloomCurve(live::Original<decima::post::BloomCurve>& original, void* bloom, std::uint64_t unused) {
    if (PairShown() && decima::post::SoftenBloom(bloom)) g_curves_softened.fetch_add(1, std::memory_order_relaxed);
    original(bloom, unused);
}

}  // namespace

void StartEyePost(const live::Host& host) {
    g_own_glow = host.value("own.glow", 1);
    void* capture = Find(host, decima::tiles::kCapture);
    g_capture_hooked = capture && live::Hook<OnCapture>::Set(host, capture);
    if (!g_capture_hooked) host.log("the eyes share one bloom capture");
    void* trace = Find(host, decima::post::kTrace);
    if (!trace || !live::Hook<OnTrace>::Set(host, trace)) host.log("the eyes share one reflection pass");
    void* shake = Find(host, decima::shake::kEvaluate);
    g_shake_hooked = shake && live::Hook<OnShake>::Set(host, shake);
    if (!g_shake_hooked) host.log("the camera shake is not held back: a pair is drawn with the game's shake");
    void* bloom = Find(host, decima::post::kBloom);
    g_bloom_hooked = bloom && live::Hook<OnBloom>::Set(host, bloom);
    if (!g_bloom_hooked) host.log("the bloom is not held back: a pair is drawn with its lens dirt");
    void* lay = Find(host, decima::bloom::kLay);
    void* run = Find(host, decima::bloom::kRunPass);
    g_tell_glow = decima::bloom::NumbersOf(lay);
    g_glow_hooked = g_tell_glow.load() && run && live::Hook<OnRunPass>::Set(host, run) && live::Hook<OnLayBloom>::Set(host, lay);
    if (!g_glow_hooked) host.log("bright lights glow less with one drawn eye: the place of the last glow cannot be told");
    void* curve = Find(host, decima::post::kBloomCurve);
    g_curve_hooked = curve && live::Hook<OnBloomCurve>::Set(host, curve);
    if (!g_curve_hooked) host.log("the bloom keeps the game's strength in a pair");
    if (const auto biases = decima::mip::BiasesOf(Find(host, decima::mip::kBiasRead))) {
        g_game_bias = biases->game;
        g_extra_bias = biases->extra;
    } else {
        host.log("the mip bias is not found: textures in a pair keep the game's detail");
    }
    const auto sites = decima::post::SitesOf(Find(host, decima::post::kMaskLoad), Find(host, decima::post::kServiceLoad),
                                             Find(host, decima::post::kFlaresStore));
    if (!sites) {
        host.log("the post effects mask is not found: a pair is drawn with the game's vignette, grain and lens effects");
        return;
    }
    if (!sites->flares) host.log("the lens flares switch is not found: lens flares stay as the game has them in a pair");
    g_flat = decima::post::Flat{};
    g_service = sites->service;
    g_mask_at = sites->mask;
    g_flares_at = sites->flares;
}

void HoldEyePost() {
    const bool pair = PairShown();
    if (const auto biases = Biases(); biases.extra) decima::mip::Hold(biases, pair);
    const auto sites = Sites();
    if (!sites.mask) return;
    decima::post::Hold(sites, pair, g_flat);
    g_pair = pair;
}

void StopEyePost() {
    if (const auto biases = Biases(); biases.extra) decima::mip::Hold(biases, false);
    g_game_bias = nullptr;
    g_extra_bias = nullptr;
    if (const auto sites = Sites(); sites.mask) decima::post::Hold(sites, false, g_flat);
    g_mask_at = nullptr;
    g_service = nullptr;
    g_flares_at = nullptr;
    g_own_glow = nullptr;
    g_glows.Reset();
    g_pair = false;
    g_shake_hooked = false;
    g_bloom_hooked = false;
    g_glow_hooked = false;
    g_curve_hooked = false;
    g_capture_hooked = false;
}

bool EyePostCommand(std::string_view request, char* answer, std::size_t size) {
    if (request != "post") return false;
    const auto sites = Sites();
    core::Json json;
    const auto mask = decima::post::ReadMask(sites);
    json.Add("ok", mask.has_value()).Add("pair", g_pair.load());
    if (mask) json.Add("mask", *mask);
    json.Add("traces_held", g_traces_held.load());
    if (const auto flares = decima::post::ReadFlares(sites)) json.Add("flares", static_cast<unsigned>(*flares));
    if (const auto vignette = decima::post::VignetteOption(sites.service)) json.Add("vignette_option", *vignette ? 1 : 0);
    if (const auto motion = decima::post::MotionBlurOption(sites.service)) json.Add("motion_blur_option", *motion ? 1 : 0);
    if (const auto flares = decima::post::FlaresOption(sites.service))
        json.Add("flares_option", static_cast<unsigned>(*flares));
    json.Add("shakes_held", g_shakes_held.load(std::memory_order_relaxed))
        .Add("bloom_captures", g_bloom_captures.load(std::memory_order_relaxed))
        .Add("bloom_tiles", g_bloom_tiles.load(std::memory_order_relaxed))
        .Add("glow_told", g_last_blooms[0].load(std::memory_order_relaxed))
        .Add("glow_in_place", g_last_blooms[1].load(std::memory_order_relaxed))
        .Add("glow_nowhere", g_last_blooms[2].load(std::memory_order_relaxed))
        .Add("dirt_held", g_dirt_held.load(std::memory_order_relaxed))
        .Add("shake_hooked", g_shake_hooked.load())
        .Add("bloom_hooked", g_bloom_hooked.load())
        .Add("curve_hooked", g_curve_hooked.load())
        .Add("glow_hooked", g_glow_hooked.load())
        .Add("curves_softened", g_curves_softened.load(std::memory_order_relaxed));
    if (const auto biases = decima::mip::Read(Biases())) json.Add("mip_bias", biases->game).Add("mip_extra", biases->extra);
    std::snprintf(answer, size, "%s", json.Text().c_str());
    return true;
}

}  // namespace ds2
