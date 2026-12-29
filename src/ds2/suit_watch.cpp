#include "ds2/suit_watch.h"

#include <atomic>

#include "core/json.h"
#include "decima/suit_battery.h"

namespace ds2 {
namespace {

std::atomic<core::SuitBattery> g_last{};
std::atomic<float> g_level = 0, g_maximum = 0;
std::atomic<std::uint64_t> g_read = 0;

}  // namespace

core::SuitBattery FollowSuitBattery(const void* player, std::uint64_t now) {
    static const auto tables = decima::ResolveSuitBatteryTables();
    static const void* of = nullptr;
    static std::uint64_t at = 0;
    static core::SuitBattery gauge;
    if (!player || !tables) {
        of = nullptr;
        return gauge = {};
    }
    if (player != of || now < at || now - at >= 100) {
        of = player;
        at = now;
        const auto charge = decima::ReadSuitCharge(reinterpret_cast<std::uintptr_t>(player), *tables);
        gauge = charge ? charge->Gauge() : core::SuitBattery{};
        g_last = gauge;
        g_level = charge ? charge->level : 0.f;
        g_maximum = charge ? charge->maximum : 0.f;
        g_read = now;
    }
    return gauge;
}

std::string SuitBatteryJson(std::uint64_t now) {
    constexpr const char* kLights[]{"blue", "yellow", "red", "green"};
    const auto read = g_read.load();
    const auto gauge = g_last.load();
    core::Json json;
    json.Add("read", read != 0 && gauge.Visible());
    if (read && now >= read) json.Add("age_ms", now - read);
    if (gauge.Visible())
        json.Add("percent", static_cast<unsigned>(gauge.percent)).Add("light", kLights[static_cast<unsigned>(gauge.light)])
            .Add("level", g_level.load()).Add("maximum", g_maximum.load());
    return json.Text();
}

}  // namespace ds2
