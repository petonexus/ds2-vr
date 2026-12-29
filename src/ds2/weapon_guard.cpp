#include "ds2/weapon_guard.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <mutex>

#include "core/guard_feel.h"
#include "core/json.h"
#include "core/live.h"
#include "decima/weapon_guard.h"
#include "ds2/find.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

constexpr unsigned kLines = 100;  // a long fight must not fill the log
decltype(live::Host::log) g_log = nullptr;
std::atomic<bool> g_ready = false;
std::mutex g_lock;
core::GuardFeel g_feel;
struct {
    unsigned hits = 0, stopped = 0, felt = 0;
    std::uint16_t kind = 0;
} g_seen;  // under the lock, like the feel

void OnWeaponGuard(live::Original<decima::GuardDamage>& original, void* context, void* attack) {
    const auto now = GetTickCount64();
    const auto* player = Steered(now) && !AnotherCamera() ? PlayerEntity() : nullptr;
    const auto before = decima::GuardContextOwns(context, player) ? decima::ReadWeaponHit(attack) : std::nullopt;
    original(context, attack);
    const auto after = before ? decima::ReadWeaponHit(attack) : std::nullopt;
    if (!after) return;

    const auto& [x, y, z, w] = before->blow.channels;
    const float push = core::Length({x, y, z});
    const bool stopped = decima::WeaponCounted(*before, *after);
    unsigned line;
    {
        const std::lock_guard lock(g_lock);
        line = ++g_seen.hits;
        g_seen.stopped += stopped;
        g_seen.kind = before->blow.kind;
        // Both hands hold it, so the blow has no nearer side: from straight ahead both feel the same.
        g_seen.felt += stopped && g_feel.Hit(now, {{0, -push, 0}, true});
    }
    if (line > kLines) return;
    char text[160];
    std::snprintf(text, sizeof text, "weapon guard: a hit of kind %u with a push of %.3g %s", before->blow.kind, push,
                  stopped ? "was stopped" : "went through");
    g_log(text);
}

}  // namespace

void StartWeaponGuard(const live::Host& host) {
    g_log = host.log;
    auto* reducer = Find(host, decima::kWeaponGuardReducer);
    g_ready = reducer && live::Hook<OnWeaponGuard>::Set(host, reducer);
}

std::array<core::Tick, 2> TakeWeaponGuardTicks(std::uint64_t now) {
    const std::lock_guard lock(g_lock);
    return g_feel.Take(now);
}

std::string WeaponGuardJson() {
    const std::lock_guard lock(g_lock);
    return core::Json().Add("ready", g_ready.load()).Add("hits", g_seen.hits).Add("stopped", g_seen.stopped)
        .Add("felt", g_seen.felt).Add("last", g_seen.kind).Text();
}

}  // namespace ds2
