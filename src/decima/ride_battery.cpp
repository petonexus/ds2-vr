#include "decima/ride_battery.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr std::size_t kBattery = 0x960;  // DSVehicleBattery, a member of every VehicleEntity

struct Fields {
    Address table;
    float level, maximum;
    std::uint32_t light;
    std::uint8_t charging, unused[3];
    float extra;
};
static_assert(sizeof(Fields) == 0x20 && offsetof(Fields, charging) == 0x14 && offsetof(Fields, extra) == 0x18);

RideBattery Sample(const DrivenSample& local, const PeoplesMovers& movers, const BatteryTables& tables) noexcept {
    RideBattery result{.state = BatteryState::Vehicle, .bike = local.bike};
    const auto ride = reinterpret_cast<Address>(local.entity);
    const auto expected = movers.vehicles[local.bike ? 1 : 0];
    Address table = 0, bound = 0;
    std::uint32_t kind = 0;
    if (!ride || !expected || !ReadMemory(ride, table) || table != expected || !ReadMemory(ride + 0x490, kind) ||
        kind != (local.bike ? 2u : 1u)) return result;
    // The vehicle and its driver still name each other.
    result.state = BatteryState::Driver;
    if (!local.driver || !ReadMemory(ride + 0x5C0, bound) || bound != local.driver || !ReadMemory(local.driver, table) ||
        table != tables.driver || !ReadMemory(local.driver + 0x30, bound) || bound != ride) return result;
    result.state = BatteryState::Battery;
    Fields fields{};
    float dead = 0;
    if (!ReadMemory(ride + kBattery, fields) || fields.table != tables.battery || !ReadMemory(ride + kBattery + 0x54, dead)) return result;
    result.state = BatteryState::Value;
    const auto amount = [](float value) { return std::isfinite(value) && value >= 0 && value <= 1e6f; };
    // A charger can fill it past the maximum. One that stops short of the maximum leaves a negative number here.
    if (!amount(fields.level) || !amount(fields.maximum) || fields.maximum < 1 || !amount(std::abs(fields.extra)) ||
        !std::isfinite(dead) || fields.charging > 1 ||
        fields.level > (fields.maximum + std::max(fields.extra, 0.f)) * 1.001f) return result;
    result.state = BatteryState::Ready;
    result.charging = fields.charging != 0;
    result.level = fields.level;
    result.maximum = fields.maximum;
    result.extra = fields.extra;
    result.dead = dead > 0 ? dead : 0;
    return result;
}

}  // namespace

std::optional<BatteryTables> ResolveBatteryTables() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const BatteryTables tables{base + 0x33AE840, base + 0x325E2A0};
    Address first = 0;
    if (!base || !ReadMemory(tables.battery, first) || first != base + 0x1F75310) return {};
    return tables;
}

RideBattery ReadRideBattery(const DrivenSample& local, const PeoplesMovers& movers, const BatteryTables& tables) noexcept {
    // The level moves a little in every update of the vehicle. What must agree is the vehicle, its driver and the capacity.
    const auto first = Sample(local, movers, tables), again = Sample(local, movers, tables);
    if (first.state != BatteryState::Ready) return first;
    if (again.state != BatteryState::Ready || first.maximum != again.maximum ||
        std::abs(first.level - again.level) > first.maximum * .05f) return {.state = BatteryState::Changed, .bike = local.bike};
    return again;
}

}  // namespace decima
