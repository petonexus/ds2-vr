#include "ds2/cargo_motion_probe.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <mutex>
#include <optional>

#include "core/json.h"
#include "decima/cargo_physics.h"
#include "decima/hand_cargo.h"
#include "ds2/cargo_throw.h"
#include "ds2/find.h"

namespace ds2 {
namespace {

using decima::CargoPhysicsFrame;
constexpr std::uint64_t kObserveMs = 4000;
struct MotionProbe {
    struct Sample {
        std::uint64_t tick;
        CargoPhysicsFrame before;
        std::optional<CargoPhysicsFrame> after;
    };
    std::uint64_t capture = 0, id = decima::kNoPiece;
    std::array<Sample, 24> samples{};
    std::size_t count = 0;
};

std::mutex g_lock;
std::atomic<std::uint64_t> g_active = 0, g_until = 0;
std::atomic<std::uint64_t> g_id = decima::kNoPiece;
std::atomic<bool> g_installed = false;
MotionProbe g_probe;

// The native release clone keeps the linear vector but clears the angular one.
std::array<std::optional<CargoThrow>, 2> g_turns;
constexpr std::uint64_t kFallMs = 250;  // from the release to the piece's first free tick, a few frames at most
struct Fall { std::uint64_t id, asked; };
std::array<std::optional<Fall>, 2> g_falls;
std::atomic<std::uint64_t> g_holds_ended = 0;
std::atomic<bool> g_pending = false;

void UpdatePending() { g_pending = g_turns[0] || g_turns[1] || g_falls[0] || g_falls[1]; }

void ApplyRelease(void* component) {
    const auto now = GetTickCount64();
    const std::lock_guard lock(g_lock);
    for (auto& fall : g_falls) {  // before the spin, which only a piece that moves takes
        if (!fall) continue;
        const auto ended = now <= fall->asked + kFallMs ? decima::EndCargoHold(component, fall->id) : std::optional(false);
        if (ended == true) ++g_holds_ended;
        if (ended) fall.reset();
    }
    for (auto& request : g_turns) {
        if (request && (now > request->until ||
            decima::SupplyCargoSpin(component, request->id, request->velocity, request->spin))) request.reset();
    }
    UpdatePending();
}

void Tick(live::Original<decima::CargoPhysicsTick>& original, void* component, float seconds) {
    if (g_pending.load(std::memory_order_acquire)) ApplyRelease(component);
    auto serial = g_active.load(std::memory_order_acquire);
    if (!serial) return original(component, seconds);
    const auto now = GetTickCount64(), id = g_id.load(std::memory_order_relaxed);
    if (now > g_until.load(std::memory_order_relaxed)) {
        g_active.compare_exchange_strong(serial, 0);
        return original(component, seconds);
    }
    const auto before = decima::ReadCargoPhysics(component, id);
    original(component, seconds);
    if (!before || serial != g_active.load(std::memory_order_acquire)) return;
    const auto after = decima::ReadCargoPhysics(component, id);
    const std::lock_guard lock(g_lock);
    if (g_probe.capture == serial && g_probe.id == id && g_probe.count < g_probe.samples.size()) {
        g_probe.samples[g_probe.count++] = {now, *before, after};
        if (g_probe.count == g_probe.samples.size()) g_active.store(0, std::memory_order_release);
    }
}

void OnPhysicsTick(live::Original<decima::CargoPhysicsTick>& original, void* component, float seconds) {
    Tick(original, component, seconds);
    FollowThrow(component);
}

std::string FrameJson(const CargoPhysicsFrame& frame) {
    auto out = core::Json().Add("gate", frame.native_gate).Add("zero_velocity_seconds", frame.zero_velocity_seconds);
    if (frame.kind) out.Add("kind", *frame.kind);
    if (frame.queued) out.Add("queued", *frame.queued);
    if (frame.body) out.Add("body", *frame.body);
    if (frame.body_rejects_velocity) out.Add("body_rejects_velocity", *frame.body_rejects_velocity);
    const auto vector = [&out](std::string_view key, core::Vec3 value) {
        const auto [x, y, z] = value;
        char vec[64];
        std::snprintf(vec, sizeof vec, "[%.9g,%.9g,%.9g]", x, y, z);
        out.Raw(key, vec);
    };
    if (frame.linear) vector("linear", *frame.linear);
    if (frame.angular) vector("angular", *frame.angular);
    return out.Text();
}

}  // namespace

void InstallCargoMotionProbe(const live::Host& host) {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    auto* target = Find(host, decima::kCargoPhysicsTick);
    g_installed = base && reinterpret_cast<std::uintptr_t>(target) == base + decima::kCargoPhysicsTickRva &&
        live::Hook<OnPhysicsTick>::Set(host, target);
}

void QueueCargoSpin(std::size_t side, const CargoThrow& request, std::uint64_t now) {
    if (!g_installed || side >= g_turns.size()) return;
    const std::lock_guard lock(g_lock);
    g_turns[side].reset();
    if (request.until < now || !(core::Length(request.spin) > 0)) return;
    g_turns[side] = request;
    if (request.until - now > 120) g_turns[side]->until = now + 120;
    g_pending = true;
}

void CancelCargoSpin() {
    const std::lock_guard lock(g_lock);
    g_turns = {};
    UpdatePending();
}

void QueueCargoFall(std::size_t side, std::uint64_t id, std::uint64_t now) {
    if (!g_installed || side >= g_falls.size() || id == decima::kNoPiece) return;
    const std::lock_guard lock(g_lock);
    g_falls[side] = Fall{id, now};
    g_pending = true;
}

void CancelCargoMotion() {
    const std::lock_guard lock(g_lock);
    g_turns = {};
    g_falls = {};
    g_pending = false;
}

std::uint64_t CargoHoldsEnded() { return g_holds_ended; }

void BeginCargoMotionProbe(std::uint64_t capture, std::uint64_t id, std::uint64_t now) {
    const std::lock_guard lock(g_lock);
    g_active.store(0, std::memory_order_release);
    g_probe = {capture, id};
    g_id.store(id, std::memory_order_relaxed);
    g_until.store(now + kObserveMs, std::memory_order_relaxed);
    if (g_installed) g_active.store(capture, std::memory_order_release);
}

void StopCargoMotionProbe() {
    const std::lock_guard lock(g_lock);
    g_active.store(0, std::memory_order_release);
    g_probe = {};
}

std::string CargoMotionProbeReport(std::uint64_t capture) {
    MotionProbe probe;
    {
        const std::lock_guard lock(g_lock);
        if (g_probe.capture == capture) probe = g_probe;
    }
    std::string rows = "[";
    for (std::size_t i = 0; i < probe.count; ++i) {
        const auto& sample = probe.samples[i];
        if (i) rows += ',';
        rows += core::Json().Add("tick", sample.tick).Raw("before", FrameJson(sample.before))
            .Raw("after", sample.after ? FrameJson(*sample.after) : "null").Text();
    }
    return core::Json().Add("installed", g_installed.load()).Add("ticks", probe.count).Raw("samples", rows + ']').Text();
}

}  // namespace ds2
