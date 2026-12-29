#include "ds2/launch_preview.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <numbers>

#include "decima/grenade_spawn.h"
#include "decima/muzzle.h"
#include "ds2/find.h"

namespace ds2 {
namespace {

struct Scope {
    decima::Gun gun;
    const void* behaviour = nullptr;
    core::Vec3 barrel;
};
thread_local std::optional<Scope> t_scope;
std::atomic<bool> g_ready = false;
std::atomic<std::uint64_t> g_count = 0;
std::atomic<float> g_turned = 0;

float* OnLauncherVelocity(live::Original<decima::GrenadeVelocity>& original, void* behaviour, float* output, const float* direction) {
    if (!t_scope || !behaviour || t_scope->behaviour != behaviour) return original(behaviour, output, direction);
    const auto v = t_scope->barrel;
    const core::Vec3 camera{direction[0], direction[1], direction[2]};
    if (const float length = core::Length(camera); length > 0)
        g_turned = std::acos(std::clamp(core::Dot(camera, v) / length, -1.f, 1.f)) * 180.f / std::numbers::pi_v<float>;
    ++g_count;
    alignas(16) const std::array along{v.x, v.y, v.z, 0.f};
    return original(behaviour, output, along.data());
}

}  // namespace

void StartLaunchPreview(const live::Host& host) {
    auto* velocity = Find(host, decima::kLauncherVelocity);
    g_ready = velocity && live::Hook<OnLauncherVelocity>::Set(host, velocity);
    if (!g_ready) host.log("gun aim: the launcher's ring keeps following the camera");
}

void StopLaunchPreview() {
    g_ready = false;
    g_count = 0;
    g_turned = 0;
}

LaunchPreview::LaunchPreview(const void* reticle, const std::optional<decima::Gun>& held) {
    if (g_ready && held && decima::OwnsPreview(reticle, *held) &&
        decima::ReadFirearmDetail(*held) == decima::FirearmDetail::GrenadeLauncher) t_scope = Scope{*held, nullptr, {}};
}

LaunchPreview::~LaunchPreview() { t_scope.reset(); }

void NoteLauncherBarrel(const void* behaviour, const void* transform) {
    if (!t_scope) return;
    const auto barrel = decima::ReadMuzzle(behaviour, transform, t_scope->gun);
    if (!barrel) return;
    t_scope->behaviour = behaviour;
    t_scope->barrel = barrel->forward;
}

LaunchPreviews BarrelPreviews() { return {g_count, g_turned}; }

}  // namespace ds2
