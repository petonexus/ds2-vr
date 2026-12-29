#include "ds2/equipment_probe.h"

#include <windows.h>

#include "core/json.h"
#include "decima/equipment_catalog.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

const char* Kind(decima::WeaponGrip grip) {
    switch (grip) {
        case decima::WeaponGrip::Pistol: return "pistol";
        case decima::WeaponGrip::LongGun: return "long";
        case decima::WeaponGrip::Cord: return "cord";
        case decima::WeaponGrip::Grenade: return "grenade";
        case decima::WeaponGrip::MechanicalDog: return "mechanical_dog";
        case decima::WeaponGrip::Boomerang: return "boomerang";
        default: return "unknown";
    }
}

const char* State(decima::CatalogRowState state) {
    using enum decima::CatalogRowState;
    switch (state) {
        case Empty: return "empty";
        case Inventory: return "inventory";
        case NonInventory: return "non_inventory";
        case Conflict: return "conflict";
        default: return "unread";
    }
}

std::string Number(const auto& value) { return value ? std::to_string(*value) : "null"; }

std::string Stock(const std::optional<decima::GrenadeStock>& stock) {
    return stock ? core::Json().Add("loaded", stock->loaded).Add("reserve", stock->reserve).Text() : "null";
}

}  // namespace

std::string EquipmentCatalogJson() {
    constexpr auto missing = R"({"ok": false, "why": "no stable local equipment catalog"})";
    const auto* player = RestPlayer(GetTickCount64());
    const auto tables = decima::ResolveGunTables();
    if (!player || !tables) return missing;
    const auto catalog = decima::ReadEquipmentCatalog(reinterpret_cast<std::uintptr_t>(player), *tables);
    if (!catalog || player != RestPlayer(GetTickCount64())) return missing;

    std::string items = "[", native = "[";
    for (std::size_t i = 1; i < catalog->slots.size(); ++i) {
        const auto& slot = catalog->slots[i];
        if (!slot.present) continue;
        if (items.size() > 1) items += ',';
        items += core::Json().Add("slot", i).Raw("model", Number(slot.model)).Raw("category", Number(slot.category))
            .Raw("detail", Number(slot.detail)).Raw("hand_grenade", slot.grenade ? (*slot.grenade ? "true" : "false") : "null")
            .Add("kind", Kind(slot.grip)).Raw("grenade_stock", Stock(slot.grenade_stock))
            .Raw("stored_grenade_stock", Stock(slot.stored_grenade_stock)).Text();
    }
    for (std::size_t i = 0; i < catalog->count; ++i) {
        const auto& row = catalog->rows[i];
        if (i) native += ',';
        native += core::Json().Add("row", i).Raw("slot", Number(row.slot)).Raw("model", Number(row.model))
            .Raw("category", Number(row.category)).Raw("reverse", Number(row.reverse)).Add("state", State(row.state))
            .Add("mapped", row.mapped).Add("equip_offered", row.equip).Text();
    }
    return core::Json().Add("ok", true).Add("coverage", catalog->complete ? "complete" : "partial")
        .Add("inventory_coverage", catalog->inventory_complete ? "complete" : "partial")
        .Add("selector_header_read", catalog->selector_read)
        .Add("row_count", catalog->count).Add("selected", catalog->selected).Add("remembered", catalog->remembered)
        .Raw("items", items + ']').Raw("rows", native + ']').Text();
}

}  // namespace ds2
