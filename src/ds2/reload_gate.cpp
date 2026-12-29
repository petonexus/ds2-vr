#include "ds2/reload_gate.h"

#include <array>
#include <atomic>
#include <utility>

#include "decima/reload_gate.h"
#include "ds2/find.h"
#include "ds2/player_fit.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

decima::GunTables g_tables{};
std::atomic<bool> g_on = false;
std::atomic<std::uint64_t> g_refused = 0;

// The player's thread, once a frame. The original runs untouched; only a request for the reload that the player did not make
// is replaced afterwards, so the gun stays out with nothing loaded and the trigger gives the game's own empty click.
template <std::size_t State>
void OnUpdate(live::Original<decima::WeaponStateUpdate>& original, void* state) {
    const auto player = reinterpret_cast<std::uintptr_t>(PlayerEntity());
    std::optional<decima::ReloadWatch> watch;
    if (g_on.load(std::memory_order_relaxed) && player && !PlayerFit().On(core::FitKey::AutoReload))
        watch = decima::WatchReload(state, player, g_tables);
    original(state);
    if (watch && decima::RefuseReload(*watch)) g_refused.fetch_add(1, std::memory_order_relaxed);
}

template <std::size_t... State>
bool HookStates(const live::Host& host, std::index_sequence<State...>) {
    const std::array places{Find(host, decima::kWeaponStateUpdates[State])...};
    return (places[State] && ...) && (live::Hook<OnUpdate<State>>::Set(host, places[State]) && ...);
}

}  // namespace

void StartReloadGate(const live::Host& host, const decima::GunTables& tables) {
    if (!HookStates(host, std::make_index_sequence<decima::kWeaponStateUpdates.size()>{})) {
        host.log("reload gate: the weapon states are not as this build has them, so the game reloads by itself");
        return;
    }
    g_tables = tables;
    g_on = true;
}

void StopReloadGate() { g_on = false; }

std::uint64_t RefusedReloads() { return g_refused.load(std::memory_order_relaxed); }

}  // namespace ds2
