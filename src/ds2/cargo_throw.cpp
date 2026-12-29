#include "ds2/cargo_throw.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <mutex>
#include <string>

#include "core/json.h"
#include "core/live.h"
#include "core/thrown_cargo.h"
#include "decima/cargo_physics.h"
#include "decima/hand_cargo.h"
#include "ds2/find.h"

namespace ds2 {
namespace {

using core::ThrownCargo;

std::mutex g_lock;
std::array<ThrownCargo, 2> g_throws;
std::atomic<bool> g_follows = false;  // some piece is in flight, so that a tick of any other costs one look
std::atomic<const std::atomic<double>*> g_strikes = nullptr;
std::atomic<EnemyGapAt*> g_enemies = nullptr;
const void* g_list = nullptr;         // the instruction that reads the game's list of blows
decltype(live::Host::log) g_log = nullptr;

unsigned g_told = 0;
std::string g_last;

void Say(const std::optional<std::string>& line) {
    if (!line) return;
    {
        const std::lock_guard lock(g_lock);
        ++g_told, g_last = *line;
    }
    if (g_log) g_log(line->c_str());
}

bool SwitchedOn() {
    const auto* on = g_strikes.load();
    return on && *on != 0;
}

}  // namespace

double ThrowStrikesAtFirst() {
    wchar_t option[2]{};
    return GetEnvironmentVariableW(L"DS2VR_THROW_STRIKES", option, 2) == 1 && option[0] == L'0' ? 0 : 1;
}

void ThrowsHearEnemies(EnemyGapAt* gap) { g_enemies = gap; }

void StartThrows(const live::Host& host) {
    g_log = host.log;
    g_list = Find(host, decima::kAttackList);
    if (host.value) g_strikes = host.value("cargo.strikes", ThrowStrikesAtFirst());
}

void StopThrows() {
    const std::lock_guard lock(g_lock);
    g_strikes = nullptr;
    g_list = nullptr;
    g_follows = false;
    g_throws = {};
}

void ThrowOpens(std::uint64_t now, std::size_t side, float speed) {
    std::optional<std::string> line;
    {
        const std::lock_guard lock(g_lock);
        line = g_throws[side].Open(now, side, speed);
    }
    Say(line);
}

std::optional<std::uint64_t> Thrower(std::uintptr_t player) {
    return SwitchedOn() && decima::HasThrownBlow(g_list) ? decima::PlayerHandle(player) : std::nullopt;
}

void ThrowGone(std::uint64_t now, std::size_t side, std::uint64_t id, bool strikes) {
    const std::lock_guard lock(g_lock);
    g_throws[side].Gone(now, id, strikes ? ThrownCargo::Kind::Strikes : SwitchedOn() ? ThrownCargo::Kind::Unknown : ThrownCargo::Kind::Off);
    g_follows = true;
}

void FollowThrow(const void* component) {
    if (!g_follows.load(std::memory_order_acquire)) return;
    const auto now = GetTickCount64();
    for (auto& flight : g_throws) {
        std::optional<std::string> line;
        {
            const std::lock_guard lock(g_lock);
            const auto id = flight.flies();
            const auto strike = id ? decima::ReadCargoStrike(component, *id) : std::nullopt;
            if (!strike) continue;
            auto* const enemies = g_enemies.load();
            line = flight.See(now, {strike->at, strike->on, strike->hit, enemies ? enemies(strike->at) : std::nullopt});
            if (line) g_follows = g_throws[0].flies() || g_throws[1].flies();
        }
        Say(line);
    }
}

void WatchThrows(std::uint64_t now) {
    for (auto& flight : g_throws) {
        std::optional<std::string> line;
        {
            const std::lock_guard lock(g_lock);
            line = flight.Over(now);
            if (line) g_follows = g_throws[0].flies() || g_throws[1].flies();
        }
        Say(line);
    }
}

std::string ThrowReport() {
    const std::lock_guard lock(g_lock);
    return core::Json().Add("told", g_told).Add("last", g_last).Text();
}

}  // namespace ds2
