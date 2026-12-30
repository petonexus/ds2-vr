#include "ds2/player_fit.h"

#include <atomic>
#include <mutex>

namespace ds2 {
namespace {

std::mutex g_lock;
core::Fit g_fit;
HeightReference g_height;
double g_seen = -1;
std::atomic<bool> g_own_scale = false;
std::atomic<std::uint64_t> g_controls = core::ControlMap{}.Packed();

}  // namespace

core::Fit PlayerFit() {
    const std::lock_guard lock(g_lock);
    return g_fit;
}

core::ControlMap PlayerControls() noexcept { return core::ControlMap::Unpack(g_controls.load(std::memory_order_relaxed)); }

void SetPlayerFit(const core::Fit& fit) {
    const std::lock_guard lock(g_lock);
    g_fit = fit;
    g_controls.store(fit.Controls().Packed(), std::memory_order_relaxed);
}

void UseOwnRenderScale(bool own) { g_own_scale = own; }

core::FitKey RenderScaleKey() { return g_own_scale ? core::FitKey::OwnRenderScale : core::FitKey::RenderScale; }

core::Fit CameraFit(double now, HeightReference reference) {
    const std::lock_guard lock(g_lock);
    g_height = reference;
    g_seen = now;
    return g_fit;
}

HeightReference LastHeight(double now) {
    const std::lock_guard lock(g_lock);
    return g_seen >= 0 && now >= g_seen && now - g_seen < .5 ? g_height : HeightReference{};
}

}  // namespace ds2
