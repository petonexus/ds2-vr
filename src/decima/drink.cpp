#include "decima/drink.h"

#include <windows.h>

#include <array>
#include <cmath>
#include <cstddef>

#include "decima/hand_state.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr std::size_t kPlayerController = 0x5658, kPlayerEquipment = 0x5718, kPlayerInventory = 0x56D0, kAction = 0x7548;
// The plugin in the controller's list, and the state of its third phase, which drinks.
constexpr std::size_t kActions = 0x73A0, kPlugin = 0x118, kActive = 8, kOwner = 0x28, kPhase = 0x118, kDrinking = 0x370, kAsked = 0x624;
constexpr std::uint8_t kDrinks = 3, kAskedBit = 1;
constexpr int kWalk = 1;
constexpr std::size_t kCanteen = 0x58 + 4 * 0x20, kInEntity = 0x20;  // EDSPlayerEquipmentEntityIndex, as for the pod
// The inventory's rows. The canteen's kind is another one from the better canteen on (0xEA08D0).
constexpr std::size_t kRows = 0x1A30, kMostRows = 0x80, kBetter = 0x4AA8, kItemHolds = 0x50;
struct Row {
    std::uint32_t unknown0;
    float water;
    std::uint8_t unknown8[2], kind, unknownB[5];
    Address item;
    std::uint8_t unknown18[0x48];
};
static_assert(sizeof(Row) == 0x60 && offsetof(Row, water) == 4 && offsetof(Row, kind) == 0xA && offsetof(Row, item) == 0x10);

Address Pointer(Address at) noexcept {
    Address value = 0;
    return at && ReadMemory(at, value) ? value : 0;
}

struct Parts {
    Address controller = 0, plugin = 0;
};
std::optional<Parts> PartsOf(Address player, const DrinkTables& tables) noexcept {
    const auto controller = Pointer(player ? player + kPlayerController : 0);
    if (!controller || Pointer(controller) != tables.controller) return {};
    const auto actions = Pointer(controller + kActions), plugin = Pointer(actions ? actions + kPlugin : 0);
    if (!plugin || Pointer(plugin) != tables.plugin || Pointer(plugin + kOwner) != controller || Pointer(plugin + kDrinking) != tables.state) return {};
    return Parts{controller, plugin};
}

}  // namespace

std::optional<DrinkTables> ResolveDrinkTables() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto hands = ResolveHandTables();
    if (!base || !hands || !IsPrimaryTable(base + 0x3259EA0, base + 0x435ECE0, 0x14C0)) return {};
    // The plugin's own start, reset and end, what its phases run, and the code that reads the wish.
    const DrinkTables tables{hands->controller, base + 0x3259EA0, base + 0x323D910, base + 0x3261B60};
    std::array<Address, 7> slots{};
    std::array<Address, 4> phases{};
    constexpr std::array<std::uint8_t, 9> kReads{0xF6, 0x83, 0x24, 0x06, 0x00, 0x00, 0x01, 0x74, 0x32};
    std::array<std::uint8_t, 9> code{};
    if (!ReadMemory(tables.plugin, slots) || slots[1] != base + 0x102C880 || slots[5] != base + 0x102C9F0 || slots[6] != base + 0x102CB10 ||
        !ReadMemory(base + 0x2E0CB80, phases) || phases[kDrinks] != base + 0xFC5DD0 || !ReadMemory(base + 0x102C953, code) || code != kReads)
        return {};
    return tables;
}

std::optional<DrinkState> ReadDrink(Address player, const DrinkTables& tables) noexcept {
    const auto parts = PartsOf(player, tables);
    int action = 0;
    std::uint8_t active = 0, phase = 0, asked = 0;
    if (!parts || !ReadMemory(parts->controller + kAction, action) || !ReadMemory(parts->plugin + kActive, active) ||
        !ReadMemory(parts->plugin + kPhase, phase) || !ReadMemory(parts->plugin + kAsked, asked)) return {};
    DrinkState now;
    now.walks = action == kWalk;
    now.drinks = active && phase == kDrinks;
    now.asked = asked & kAskedBit;

    const auto equipment = Pointer(player + kPlayerEquipment);
    if (equipment && Pointer(equipment) == tables.equipment)
        if (const auto handle = Pointer(equipment + kCanteen); handle > kInEntity) {
            now.carried = true;
            now.place = ReadEntityFrame(reinterpret_cast<const void*>(handle - kInEntity));
        }
    return now;
}

CanteenWater ReadCanteenWater(Address player) noexcept {
    const auto inventory = Pointer(player ? player + kPlayerInventory : 0);
    std::uint32_t better = 0;
    std::array<Row, kMostRows> rows;  // in one read
    if (inventory && ReadMemory(inventory + kBetter, better) && ReadMemory(inventory + kRows, rows))
        for (std::size_t i = 1; i < rows.size(); ++i) {
            if (rows[i].kind != (better ? 2 : 1)) continue;
            std::int32_t holds = 0;
            if (rows[i].item && ReadMemory(rows[i].item + kItemHolds, holds) && std::isfinite(rows[i].water) && holds > 0)
                return {rows[i].water, static_cast<float>(holds)};
            break;
        }
    return {};
}

bool AskToDrink(Address player, const DrinkTables& tables, bool wanted) noexcept {
    const auto now = ReadDrink(player, tables);
    const auto parts = PartsOf(player, tables);
    if (!now || !parts || now->asked == wanted) return false;
    if (wanted && (!now->walks || now->drinks || !now->carried || !(ReadCanteenWater(player).water > 0))) return false;
    auto& flags = *reinterpret_cast<std::uint8_t*>(parts->plugin + kAsked);
    flags = static_cast<std::uint8_t>(wanted ? flags | kAskedBit : flags & ~kAskedBit);
    return true;
}

}  // namespace decima
