#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "decima/grenade_spawn.h"

namespace decima {

struct CatalogItem {
    bool present = false;
    std::optional<std::uint16_t> model;
    std::optional<std::uint8_t> category, detail;
    std::optional<bool> grenade;
    std::optional<GrenadeStock> grenade_stock, stored_grenade_stock;
    WeaponGrip grip = WeaponGrip::Other;
    bool operator==(const CatalogItem&) const = default;
};

enum class CatalogRowState { Unread, Empty, Inventory, NonInventory, Conflict };

struct CatalogRow {
    std::optional<std::uint16_t> model;
    std::optional<std::uint8_t> category, slot, reverse;
    CatalogRowState state = CatalogRowState::Unread;
    bool mapped = false, equip = false;
    bool operator==(const CatalogRow&) const = default;
};

struct EquipmentCatalog {
    std::array<CatalogItem, 96> slots{};
    std::array<CatalogRow, 224> rows{};
    unsigned count = 0, selected = 0, remembered = 0;
    bool complete = false, inventory_complete = false, selector_read = false;
    bool operator==(const EquipmentCatalog&) const = default;
};

// Reads every row in the game's selector and every carried slot. No selection request or write.
std::optional<EquipmentCatalog> ReadEquipmentCatalog(std::uintptr_t player, const GunTables& tables) noexcept;

}  // namespace decima
