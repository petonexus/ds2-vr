#include "ds2/boomerang.h"

#include <atomic>
#include <mutex>
#include <optional>

#include "core/flying_weapon.h"
#include "core/grenade_state.h"
#include "decima/grenade_spawn.h"

namespace ds2 {
namespace {

using Where = core::FlyingWeapon::Where;

const std::atomic<double>* g_by_hand = nullptr;
std::mutex g_mutex;
std::optional<decima::Gun> g_gun;  // the last one that was out
std::optional<decima::BoomerangFlight> g_says;
core::FlyingWeapon g_flight;

bool ByHand() { return g_by_hand && g_by_hand->load() > 0; }

Where LookLocked(std::uint64_t now) {
    g_says = g_gun ? decima::ReadBoomerangFlight(*g_gun) : std::nullopt;
    return g_flight.Follow(now, g_says ? std::optional(g_says->flying) : std::nullopt);
}

}  // namespace

void StartBoomerang(const live::Host& host) { g_by_hand = host.value("boomerang.hand", 0); }

void StopBoomerang() {
    g_by_hand = nullptr;
    const std::lock_guard lock(g_mutex);
    g_gun.reset();
    g_says.reset();
    g_flight = {};
}

bool BoomerangByHand(const decima::Gun& gun, decima::WeaponGrip grip, std::uint64_t now) {
    if (grip != decima::WeaponGrip::Boomerang || !gun.id) return false;
    constexpr std::uint8_t kDrawing = 1;  // which is also how the game takes it out of the air
    const std::lock_guard lock(g_mutex);
    if (!g_gun || g_gun->weapon != gun.weapon) g_flight = {};
    g_gun = gun;
    const bool away = LookLocked(now) == Where::Away;
    return ByHand() && (away || gun.state == kDrawing || core::GrenadeInHand(gun.state));
}

void SayBoomerang(core::Json& reply, std::uint64_t now, bool out) {
    const std::lock_guard lock(g_mutex);
    const auto where = LookLocked(now);
    if (!ByHand()) return;
    if (where == Where::Away) {
        if (!out) reply.Add("grenade", g_gun->id);
        reply.Add("grenade_away", true);
    } else if (where == Where::Back) reply.Add("grenade_back", true);
}

std::string BoomerangReport(std::uint64_t now) {
    const std::lock_guard lock(g_mutex);
    const auto where = LookLocked(now);
    core::Json report;
    report.Add("by_hand", ByHand()).Add("model", g_gun ? g_gun->id : std::uint16_t{0}).Add("readable", g_says.has_value())
        .Add("where", where == Where::Away ? "away" : where == Where::Back ? "back" : "hand")
        .Add("flights", g_flight.flights()).Add("returns", g_flight.returns()).Add("last_ms", g_flight.last_ms())
        .Add("given_up", g_flight.given_up());
    return report.Text();
}

}  // namespace ds2
