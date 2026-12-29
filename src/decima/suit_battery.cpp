#include "decima/suit_battery.h"

#include <windows.h>

#include <cmath>
#include <cstddef>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr std::size_t kInventory = 0x56D0, kOwner = 0x58, kBattery = 0x16C58, kGreen = 0x16C4D;
// The game compares the level itself, not its share of the maximum.
constexpr float kBlueAbove = 300, kYellowAbove = 150;

struct Fields {
    Address table;
    float level, maximum;
};
static_assert(sizeof(Fields) == 0x10);

std::optional<SuitCharge> Sample(Address player, const SuitBatteryTables& tables) noexcept {
    using enum core::SuitBattery::Light;
    Address inventory = 0, table = 0, owner = 0;
    Fields fields{};
    std::uint8_t green = 0;
    if (!player || !ReadMemory(player + kInventory, inventory) || !inventory || !ReadMemory(inventory, table) ||
        table != tables.inventory || !ReadMemory(inventory + kOwner, owner) || owner != player ||
        !ReadMemory(inventory + kBattery, fields) || fields.table != tables.battery || !ReadMemory(inventory + kGreen, green) ||
        green > 1 || !std::isfinite(fields.level) || !std::isfinite(fields.maximum) || fields.level < 0 ||
        fields.maximum < 1 || fields.maximum > 1e6f || fields.level > fields.maximum * 2) return {};  // some chargers overfill it
    return SuitCharge{fields.level, fields.maximum,
                      green ? Green : fields.level > kBlueAbove ? Blue : fields.level > kYellowAbove ? Yellow : Red};
}

}  // namespace

std::optional<SuitBatteryTables> ResolveSuitBatteryTables() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const SuitBatteryTables tables{base + 0x324AEA8, base + 0x324B988};
    Address inventory = 0, battery = 0;
    if (!base || !ReadMemory(tables.inventory, inventory) || inventory != base + 0xE86730 ||
        !ReadMemory(tables.battery, battery) || battery != base + 0xE86310) return {};
    return tables;
}

std::optional<SuitCharge> ReadSuitCharge(std::uintptr_t player, const SuitBatteryTables& tables) noexcept {
    const auto first = Sample(player, tables), again = Sample(player, tables);
    if (!first || !again || first->maximum != again->maximum ||
        std::abs(first->level - again->level) > first->maximum * .05f) return {};
    return again;
}

}  // namespace decima
