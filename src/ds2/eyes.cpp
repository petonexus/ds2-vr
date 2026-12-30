#include "ds2/eyes.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <mutex>

#include "core/measure_scale.h"
#include "core/pair_share.h"
#include "decima/eye_pair.h"
#include "decima/head_view.h"
#include "decima/render_settings.h"
#include "decima/view_match.h"
#include "ds2/one_eye.h"
#include "ds2/pair_load.h"
#include "ds2/qpc.h"
#include "ds2/short_wait.h"

namespace ds2 {
namespace {

std::mutex g_lock;
std::optional<EyeLens> g_lens;
struct PoseLens {
    std::uint64_t serial = 0;
    EyeLens lens{};
};
std::array<PoseLens, 64> g_pose_lenses{};  // same span as the XR head history
std::atomic<float> g_scale = decima::kStandardEyeScale;
std::atomic<bool> g_pico = false;
std::uint64_t g_pair_lens = 0;  // for the render thread alone

std::uint64_t LensFor(std::uint64_t serial) {
    const std::lock_guard lock(g_lock);
    if (serial && g_pose_lenses[serial % g_pose_lenses.size()].serial == serial) return serial;
    return std::ranges::max(g_pose_lenses, {}, &PoseLens::serial).serial;
}
std::atomic<float> g_alone_scale = 0, g_held_scale = 0;  // while the game draws one eye, and a trial's. 0: none
std::atomic<one_eye::Way> g_way = one_eye::Way::Both;     // of the last pair
std::atomic<std::int32_t> g_lone_width = 0;               // and how wide its only eye was, where that is not its tile (one_eye::LoneWidth)

std::optional<decima::EyeViews> ViewsOf(decima::ViewFrustum head, const EyeLens& lens) {
    if (lens.from) {
        const auto moved = decima::TransformView(head, *lens.from);
        if (!moved) return {};
        head = *moved;
    }
    // Explicit zero is the coincident-camera control. Preserve the legacy floor for positive baselines.
    const float half = lens.separation == 0 ? 0 : (std::max)(lens.separation, 1e-4f) / 2;
    return decima::BuildEyePair(head, {{{}, {-half, 0, 0}}, {{}, {half, 0, 0}}}, lens.fields, lens.own_near);
}

bool HasCameras(const decima::EyeRecords& pair) {
    return std::ranges::all_of(pair.records, [](const auto& eye) {
        const auto built = decima::ProducedFromCopy(eye.bytes);
        return built && decima::ValidCamera(built->camera);
    });
}

std::optional<decima::EyeRecords> ThroughLens(const void* source, const decima::ViewFrustum& head, const EyeLens& lens,
                                             decima::EyeRecordBuilders builders, const decima::EyeRecords* last_frame, std::int32_t width) {
    const auto eyes = ViewsOf(head, lens);
    if (!eyes) return {};
    // Of one eye alone both records are its own, so that whoever asks for a pair finds one.
    const auto way = one_eye::Goes() ? one_eye::Choose(*eyes, lens.fields, last_frame != nullptr, lens.own) : one_eye::Way::Both;
    g_way = way;
    const auto wide = way == one_eye::Way::Both ? 0 : one_eye::LoneWidth(width, EyeScaleHeld() ? 0.f : g_alone_scale.load(), g_scale);
    g_lone_width = wide;
    const auto &first = way == one_eye::Way::Right ? eyes->right : eyes->left, &second = way == one_eye::Way::Left ? eyes->left : eyes->right;
    return decima::BuildEyeRecords(source, first, second, builders, decima::EyeProjection::PreserveFrusta, last_frame, wide);
}

}  // namespace

void SetEyeLens(const std::optional<EyeLens>& lens) {
    const std::lock_guard lock(g_lock);
    if (!lens || !g_lens) g_pose_lenses = {};
    g_lens = lens;
}

void RecordEyeLens(std::uint64_t serial, const EyeLens& lens) {
    if (!serial) return;
    const std::lock_guard lock(g_lock);
    if (g_lens) g_pose_lenses[serial % g_pose_lenses.size()] = {serial, lens};
}

std::optional<EyeLens> CurrentEyeLens(std::uint64_t serial) {
    const std::lock_guard lock(g_lock);
    const auto& saved = g_pose_lenses[serial % g_pose_lenses.size()];
    if (serial && saved.serial == serial) return saved.lens;
    return g_lens;
}

void SetEyeScale(float fraction) {
    if (!std::isnan(fraction)) g_scale = std::clamp(fraction, 0.5f, 1.0f);
}

void LimitForPico(bool active) { g_pico = active; }

float EyeScale(unsigned* pico_limit) {
    const bool limited = g_pico.load();
    if (pico_limit) *pico_limit = limited ? static_cast<unsigned>(decima::kStandardEyeScale * 100 + .5f) : 0;
    if (limited) return (std::min)(g_scale.load(), decima::kStandardEyeScale);
    if (const float held = g_held_scale; held > 0) return held;
    if (const auto sample = core::MeasureEyeScale(GetTickCount64()); sample > 0) return sample;
    return one_eye::Alone() || one_eye::OneSize() ? one_eye::LoneSizeOf(g_alone_scale, g_scale).height : g_scale.load();
}

bool LoneEyeHasItsOwnSize() { return !EyeScaleHeld() && one_eye::LoneSizeOf(g_alone_scale, g_scale).height > g_scale; }

float EyeScaleOfBoth() { return g_scale; }

bool FindEyeScale(float fraction) {
    if (EyeScaleHeld() || std::isnan(fraction)) return false;
    g_alone_scale = std::clamp(fraction, 0.5f, core::PairShare::kMost);
    return true;
}

void HoldEyeScale(std::optional<float> fraction) { g_held_scale = fraction ? std::clamp(*fraction, 0.5f, 1.0f) : 0; }
bool EyeScaleHeld() { return g_held_scale > 0 || core::MeasureEyeScale(GetTickCount64()) > 0; }

std::optional<decima::EyeRecords> MakeEyes(const void* source, decima::ViewFrustum head, decima::EyeRecordBuilders builders,
                                           const std::array<std::int32_t, 4>& viewport, float half_width,
                                           const decima::EyeRecords* last_frame, std::uint64_t serial) {
    std::optional<decima::EyeRecords> pair;
    if (const auto lens = LensOfPair(serial)) {
        pair = ThroughLens(source, head, *lens, builders, last_frame, viewport[2] - viewport[0]);
    } else {
        // Each tile gets its own centered horizontal frustum, half of the one given here.
        if (half_width > 0) {
            const float tile = static_cast<float>(viewport[2] - viewport[0]) / 2;
            head.right = 2 * half_width * head.near_plane;
            head.left = -head.right;
            head.top = half_width * head.near_plane * static_cast<float>(viewport[3] - viewport[1]) / tile;
            head.bottom = -head.top;
        }
        const auto left = decima::TransformView(head, {{}, {-0.032f, 0, 0}});
        const auto right = decima::TransformView(head, {{}, {0.032f, 0, 0}});
        if (!left || !right) return {};
        pair = decima::BuildEyeRecords(source, *left, *right, builders, decima::EyeProjection::FitSideBySide, last_frame);
    }
    if (!pair || !HasCameras(*pair)) return {};
    return pair;
}

std::optional<decima::EyeRecords> MakeSceneEyes(const void* source, const decima::ViewFrustum& camera, const EyeLens& lens,
                                                decima::EyeRecordBuilders builders, const decima::EyeRecords* last_frame, std::int32_t headset_width) {
    one_eye::Begin(headset_width > 0 && !g_pico);
    g_pair_lens = 0;
    auto pair = ThroughLens(source, camera, lens, builders, last_frame, headset_width);
    if (!pair || !HasCameras(*pair)) return {};
    return pair;
}

std::int32_t LoneEyeWidth() { return g_lone_width; }

std::optional<decima::FirstEye> FirstEyeOf(const decima::ViewFrustum& head, const EyeLens& lens) {
    const auto eyes = ViewsOf(head, lens);
    if (!eyes) return {};
    const auto way = one_eye::Goes() ? g_way.load() : one_eye::Way::Both;
    return decima::FirstEye{way == one_eye::Way::Right ? eyes->left : eyes->right, way != one_eye::Way::Both, g_lone_width};
}

std::optional<EyeLens> LensOfPair(std::uint64_t serial) {
    g_pair_lens = one_eye::Begin(!g_pico) ? LensFor(serial) : 0;
    return CurrentEyeLens(g_pair_lens ? g_pair_lens : serial);
}

std::uint64_t PairLens() { return g_pair_lens; }

void DrawnEyes::Drew(bool pair, std::uint64_t now, bool screen) {
    auto state = state_.load();
    screen = screen && pair;
    if (state.pair != pair || state.screen != screen || now - state.last > (state.pair ? kGoneMs : kIdleMs)) state.changed = now;
    state.pair = pair;
    state.screen = screen;
    state.last = now;
    state_ = state;
}

Drawn DrawnEyes::Showing(std::uint64_t now) const {
    const auto state = state_.load();
    // A tick read on another thread just before the consumer stored a later one is no older than that frame.
    now = std::max({now, state.last, state.changed});
    // With no view for a while it is a menu or a loading screen. After a pair that takes longer to say: a slow game's next pair,
    // taken for a flat picture, would show both eyes side by side on the screen.
    if (now - state.last > kIdleMs) return state.pair && now - state.last <= kGoneMs ? Drawn::Changing : Drawn::Flat;
    if (state.pair) return now - state.changed >= kSettleMs ? Drawn::Pair : Drawn::Changing;
    return now - state.changed >= kLagMs ? Drawn::Flat : Drawn::Changing;
}

DrawnEyes& GameEyes() {
    static DrawnEyes eyes;
    return eyes;
}

void PairClock::Start(bool requested, bool generated, bool own) {
    Stop();
    waits_ = waited_us_ = 0;
    restart_ = true;
    own_ = own;
    enabled_ = requested && !generated;
    generated_ = generated;
    loop_ = {};
}

void PairClock::Stop() {
    enabled_ = generated_ = false;
    pulse_.store({});
    sent_.store({});
    woke_.Signal();
    Adjust(0);
}

void PairClock::Pulse(std::int64_t period_ns, bool world, bool panel) {
    if (enabled_) pulse_ = world && (own_ || !panel) ? core::PairPulse::From(QpcSeconds(), period_ns, own_ ? core::RefreshesPerPair(period_ns) : 2) :
                                                 core::PairPulse{};
    if (!generated_) return;
    Sent next;
    if (world) {
        next.until = loop_.Next(QpcSeconds(), static_cast<double>(period_ns) * 1e-9);
        next.head = ++heads_;
        next.loop = loop_.seconds();
    }
    sent_ = next;
    woke_.Signal();
}

unsigned PairClock::Limit() const {
    return enabled_ ? pulse_.load().Limit(QpcSeconds()) : 0;
}

void PairClock::FreshHead() {
    const auto drawing = [] { return GameEyes().Showing(GetTickCount64()) == Drawn::Pair; };
    auto sent = sent_.load();
    const double began = QpcSeconds();
    double now = began, left = drawing() ? fresh_.Left(now, sent.head, sent.until, sent.loop) : 0;
    const bool waited = left > 0;
    while (left > 0) {
        // The event may still hold a head that was already drawn: only another number ends the wait early.
        if (woke_.Wait(static_cast<DWORD>(left * 1000) + 1) == WAIT_FAILED) break;
        sent = sent_.load();
        now = QpcSeconds();
        left = fresh_.Left(now, sent.head, sent.until, sent.loop);
    }
    fresh_.Draw(now, sent.head, waited);
    if (!waited) return;
    ++waits_;
    waited_us_ += static_cast<std::uint64_t>(std::max(0.0, now - began) * 1.0e6);
}

void PairClock::BeforeCamera() {
    if (!(enabled_ || generated_) || busy_.test_and_set()) return;
    if (restart_.exchange(false)) schedule_ = {}, fresh_ = {};
    GamePairLoad().Camera();
    if (generated_) {
        FreshHead();
        busy_.clear();
        return;
    }
    const auto pulse = GameEyes().Showing(GetTickCount64()) == Drawn::Pair ? pulse_.load() : core::PairPulse{};
    const double now = QpcSeconds();
    const auto seconds = schedule_.Wait(now, pulse, phase_us());
    if (seconds > .0001) {
        static const ShortWait timer;
        const bool waited = timer.Pair(now, seconds);
        const double woke = QpcSeconds();
        schedule_.AfterWait(woke);
        if (waited) {
            ++waits_;
            waited_us_ += static_cast<std::uint64_t>(std::max(0.0, woke - now) * 1.0e6);
        }
    }
    busy_.clear();
}

PairClock& GamePairClock() {
    static PairClock clock;
    return clock;
}

core::FrameHeads& GameHeads() {
    static core::FrameHeads heads([] {
        LARGE_INTEGER rate{};
        QueryPerformanceFrequency(&rate);
        return rate.QuadPart;
    }());
    return heads;
}

}  // namespace ds2
