#include "decima/gun_select.h"

#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>

#include "core/ideas.h"
#include "decima/equipment_catalog.h"
#include "decima/grenade_spawn.h"
#include "decima/gun_give.h"
#include "decima/hand_cargo.h"
#include "decima/memory.h"
#include "decima/piece_facts.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr std::size_t kController = 0x5658, kAttackParent = 0x73A0, kAttack = 0x108;
constexpr std::size_t kInventory = 0x68, kButtonSource = 0x60, kState = 0x118, kInUse = 0x148, kHandleOffset = 0x20;
constexpr std::size_t kSelectorObject = 0x58, kWheel = 0x3A0, kSelectorFlags = 6;
constexpr std::size_t kWeaponParameter = 0x2180, kWeaponId = 0x2188, kWeaponCategory = 0x39, kWeaponDetail = 0x3A, kWeaponName = 0x2D0,
                      kWeaponMenuItem = 0x28, kMenuItemName = 0x20;
constexpr std::uint8_t kFirearm = 1, kThrow = 2, kBuilder = 4, kSpray = 7;  // EDSWeaponCategory
constexpr std::uint16_t kFirstRopePile = 109, kLastRopePile = 111, kElectricPile = 112;  // EDSWeaponId
constexpr std::size_t kPressWords = 0x288;  // functions 171 and 252: two words apart
constexpr std::uint32_t kSubjectCamera = 4;
constexpr std::size_t kEntries = 0xC0, kSlots = 96, kPlayersInventory = 0x56D0, kSlotsChanged = 0x4AD5;
constexpr Address kSelectorGlobal = 0xA1DED00, kWeaponTable = 0x33B1500, kAmmoParameterTable = 0x33C4E80;

// A single read, only on a press. Nothing in an entry is written except the picked byte.
struct Entry {
    std::byte before[0x11];
    std::uint8_t picked;
    std::byte middle[0xE];
    Address entity;
    Address piece;  // the packed one, zero for a weapon that is no piece of cargo
    std::byte after[0x10];
};
struct Selection {
    Entry entries[kSlots];
    std::uint32_t index, selected;
};
static_assert(offsetof(Entry, entity) == 0x20 && offsetof(Entry, piece) == 0x28 && sizeof(Entry) == 0x40);
static_assert(kEntries + offsetof(Selection, index) == 0x18C0 && kEntries + offsetof(Selection, selected) == 0x18C4);

Address Pointer(Address at) noexcept {
    Address value = 0;
    return ReadMemory(at, value) ? value : 0;
}

struct Parts {
    Address plugin, inventory, buttons;
    bool operator==(const Parts&) const = default;
};

Parts Locate(Address player, const GunTables& tables) noexcept {
    const auto controller = player ? Pointer(player + kController) : 0;
    if (!controller || !tables.controller || Pointer(controller) != tables.controller) return {};
    const auto parent = Pointer(controller + kAttackParent);
    const auto plugin = parent ? Pointer(parent + kAttack) : 0;
    if (!plugin || !tables.attack || Pointer(plugin) != tables.attack) return {};
    const auto inventory = Pointer(plugin + kInventory);
    return {plugin, inventory, inventory ? Pointer(inventory + kButtonSource) : 0};
}

Address InactiveWheel(Address location) noexcept {
    const auto holder = Pointer(location);
    const auto object = holder ? Pointer(holder + kSelectorObject) : 0;
    std::uint8_t flags = 0;
    // The native wheel may be visible, available, or own a quick action on release.
    return object && ReadMemory(object + kWheel + kSelectorFlags, flags) && !(flags & 7) ? object + kWheel : 0;
}

struct Item {
    std::uint16_t id;
    std::uint8_t category;
    std::uint8_t detail;
};

bool PileId(std::uint16_t id) noexcept { return id >= kFirstRopePile && id <= kElectricPile; }

bool IsBuilder(const Item& item) noexcept {
    return item.category == kBuilder || (item.category == kThrow && PileId(item.id) && item.detail == 32);
}

std::optional<Item> Weapon(Address entity, bool describe_firearm = false) noexcept {
    const auto parameter = entity ? Pointer(entity + kWeaponParameter) : 0;
    std::uint8_t category = 0, detail = 0;
    std::uint16_t id = 0;
    if (!parameter || !ReadMemory(parameter + kWeaponCategory, category) || category < 1 || category > 9 ||
        !ReadMemory(entity + kWeaponId, id) ||
        ((category == kBuilder || (category == kThrow && PileId(id))) && !ReadMemory(parameter + kWeaponDetail, detail))) return {};
    if (((category == kFirearm && describe_firearm) || (category == kThrow && !detail) || category == kSpray) &&
        !ReadMemory(parameter + kWeaponDetail, detail)) detail = 0;
    return Item{id, category, detail};
}

std::optional<core::Gear> BuilderGear(const Item& item) noexcept {
    if (!IsBuilder(item)) return {};
    // EDSWeaponDetailCategory, from the game metadata for the selector's supported build.
    switch (item.detail) {
        case 30: return core::Gear::Cqp;
        case 31: return core::Gear::Ladder;
        case 32:
            if (item.id >= kFirstRopePile && item.id <= kLastRopePile) return core::Gear::ClimbingAnchor;
            if (item.id == kElectricPile) return core::Gear::ElectricPile;
            return {};
        case 33: return core::Gear::DeployableCover;
        case 34: return core::Gear::DeployableTurret;
        default: return {};
    }
}

// What else he carries and the game's own wheel offers: a spray, a machine, his companion and a disc. EDSWeaponDetailCategory. In some places
// it also lists strikes that the hand cannot equip. The melee, the body's own and the vehicle's
// are left out as well.
bool LooseItem(const Item& item) noexcept {
    return core::Ideas::On(core::Idea::Items) &&
           ((item.category == kThrow && item.detail >= 19 && item.detail <= 21) || (item.category == kSpray && item.detail == 37));
}

std::optional<core::Gear> GearOf(Address entity, const Item& item) noexcept {
    const auto grip = GripOf({entity, 0, item.id});
    if (grip == WeaponGrip::Grenade) return core::Gear::Grenade;
    if (IsBuilder(item)) return BuilderGear(item);
    switch (grip) {
        case WeaponGrip::Cord: return core::Gear::Cord;
        case WeaponGrip::Pistol: return core::Gear::Pistol;
        case WeaponGrip::LongGun: return core::Gear::LongGun;
        case WeaponGrip::MechanicalDog: return core::Gear::MechanicalDog;
        case WeaponGrip::Boomerang: return core::Gear::Boomerang;
        default: return item.category == 1 ? std::optional(core::Gear::Firearm) : LooseItem(item) ? std::optional(core::Gear::Item) : std::nullopt;
    }
}

// As the game calls the thing itself, in its description, or the entry of its menus, or the packed piece, in its cargo menu. The
// companion is no piece of cargo, and its description has no name (run of 26 December). Empty when the game has none.
std::array<char, core::kRowText> NameOf(Address entity, Address piece, Address table) noexcept {
    std::array<char, core::kRowText> text{};
    const auto parameter = Pointer(entity + kWeaponParameter);
    core::CargoFacts named;
    if (parameter) ReadText(Pointer(parameter + kWeaponName), table, named.name);
    if (const auto entry = named.Name().empty() && parameter ? Pointer(parameter + kWeaponMenuItem) : 0)
        ReadText(Pointer(entry + kMenuItemName), table, named.name);
    if (named.Name().empty() && piece)
        if (const auto facts = ReadPieceFacts(piece, PieceId(piece), table)) named = *facts;
    auto size = std::min(named.Name().size(), text.size() - 1);
    while (size && (static_cast<unsigned char>(named.name[size]) & 0xC0) == 0x80) --size;  // never half a letter at the end
    std::copy_n(named.name.begin(), size, text.begin());
    return text;
}

// The selector can filter slots from the inventory and can deny the equip command on others.
// Read only on a press and recheck the selected row before committing. The command list is rebuilt each frame.
constexpr std::uint8_t kEquip = 0, kPutOff = 1, kPutOffWorn = 2;
bool Offered(Address wheel, unsigned slot, const Item& item, std::uint8_t wanted = kEquip) noexcept {
    constexpr Address kCount = 5, kToRow = 7, kToSlot = 0xE7, kFirst = 0x1C8, kStride = 0x118;
    constexpr Address kId = 2, kCategory = 4, kUnavailable = 0xED, kCountCommands = 0x108, kCommands = 0x110;
    std::uint8_t count = 0, row = 0, back = 0, category = 0, flags = 0;
    std::uint16_t id = 0;
    if (!wheel || !ReadMemory(wheel + kCount, count) || !count || count > kToSlot - kToRow ||
        !ReadMemory(wheel + kToRow + slot, row) || row >= count ||
        !ReadMemory(wheel + kToSlot + row, back) || back != slot) return false;
    const auto at = wheel + kFirst + kStride * row;
    std::int32_t size = 0;
    if (!ReadMemory(at + kId, id) || id != item.id || !ReadMemory(at + kCategory, category) || category != item.category ||
        !ReadMemory(at + kUnavailable, flags) || (flags & 2) || !ReadMemory(at + kCountCommands, size) ||
        size <= 0 || size > 32) return false;
    const auto list = Pointer(at + kCommands);
    if (!list) return false;
    for (int i = 0; i < size; ++i) {
        std::array<std::uint8_t, 4> command;
        if (!ReadMemory(list + i * command.size(), command)) return false;
        if (command[0] == wanted) return command[1] && command[2] && !command[3];
    }
    return false;
}

// Whether the game lets the packed piece leave its place now. Its own commands for the hands (3 and 4) are only there for a worn
// piece, as its way to throw that away. Putting off is there for each, under the same conditions but for the free hand.
bool MayLeave(Address wheel, unsigned slot, const Item& item) noexcept {
    return Offered(wheel, slot, item, kPutOff) || Offered(wheel, slot, item, kPutOffWorn);
}

// Only items represented by their own active row can be drawn. A fresh press favours firearms over the
// otherwise first cord. Advancing visits each distinct carried item, including the cord, then wraps.
unsigned Choose(const Selection& selection, Address wheel, Address remembered, std::uint16_t remembered_id, bool advance) noexcept {
    unsigned first = 0, firearm = 0, preferred = 0;
    std::array<bool, kSlots> available{};
    for (unsigned i = 1; i < kSlots; ++i) {
        const auto entity = selection.entries[i].entity;
        const auto item = Weapon(entity);
        if (!item || (item->category != 1 && item->category != 5) || !Offered(wheel, i, *item) ||
            GearOf(entity, *item) == core::Gear::Grenade) continue;
        available[i] = true;
        if (!first) first = i;
        if (!firearm && item->category == 1) firearm = i;
        if (entity == remembered && item->id == remembered_id) preferred = i;
        if (!preferred && selection.selected == i && entity != remembered) preferred = i;
    }
    const auto current = selection.index ? selection.index : preferred;
    if (advance && current) {
        for (unsigned step = 1; step < kSlots; ++step) {
            const auto i = static_cast<unsigned>((current + step) % kSlots);
            if (available[i] && selection.entries[i].entity != selection.entries[current].entity) return i;
        }
        return 0;
    }
    if (preferred) return preferred;
    return firearm ? firearm : first;
}

bool Consistent(const Selection& selection) noexcept {
    // The native game can remember a weapon while both hands are empty.
    if (selection.index >= kSlots || selection.selected >= kSlots ||
        (selection.index && selection.index != selection.selected)) return false;
    // Empty hands may start unmarked. A selected weapon must be the only marked slot.
    for (unsigned i = 0; i < kSlots; ++i) {
        const auto picked = selection.entries[i].picked;
        if (picked > 1 || (picked && i != selection.index) || (i && i == selection.index && !picked)) return false;
    }
    return true;
}

bool Writable(Address start) noexcept {
    MEMORY_BASIC_INFORMATION region{};
    if (start % alignof(Selection) || !VirtualQuery(reinterpret_cast<const void*>(start), &region, sizeof region) ||
        region.State != MEM_COMMIT || region.Type != MEM_PRIVATE || region.Protect != PAGE_READWRITE) return false;
    const auto offset = start - reinterpret_cast<Address>(region.BaseAddress);
    return region.RegionSize >= sizeof(Selection) && offset <= region.RegionSize - sizeof(Selection);
}

bool Mark(Address at, char before, char after) noexcept {
    __try {
        return _InterlockedCompareExchange8(reinterpret_cast<volatile char*>(at), after, before) == before;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION || GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR
                    ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

// Both indices change in one operation, provided the game has not started another selection.
bool ChangeIndices(Address at, const Selection& before, unsigned after) noexcept {
    const auto oldPair = (static_cast<LONG64>(before.selected) << 32) | before.index;
    const auto newPair = (static_cast<LONG64>(after ? after : before.index) << 32) | after;
    __try {
        return InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(at), newPair, oldPair) == oldPair;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION || GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR
                    ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

bool Move(Address start, const Selection& selection, unsigned next) noexcept {
    if (!Writable(start)) return false;
    const auto index = selection.index;
    const auto oldEntry = start + index * sizeof(Entry), newEntry = start + next * sizeof(Entry);
    Address oldEntity = 0, newEntity = 0;
    if (!ReadMemory(oldEntry + offsetof(Entry, entity), oldEntity) || oldEntity != selection.entries[index].entity ||
        !ReadMemory(newEntry + offsetof(Entry, entity), newEntity) || newEntity != selection.entries[next].entity) return false;
    const auto oldMark = oldEntry + offsetof(Entry, picked), newMark = newEntry + offsetof(Entry, picked);
    const bool clear = selection.entries[index].picked != 0;
    if (clear && !Mark(oldMark, 1, 0)) return false;
    if (Mark(newMark, 0, 1)) {
        if (ChangeIndices(start + offsetof(Selection, index), selection, next)) return true;
        Mark(newMark, 1, 0);
    }
    if (clear) Mark(oldMark, 0, 1);
    return false;
}

}  // namespace

std::optional<unsigned> OfferedGunSlot(std::uintptr_t player, const GunTables& tables, const Gun& gun) noexcept {
    if (!gun.id || (gun.state != 2 && gun.state != 4)) return {};
    const auto parts = Locate(player, tables);
    const auto wheel = InactiveWheel(tables.selector);
    Selection selection;
    const auto start = parts.inventory + kEntries;
    if (!parts.inventory || !wheel || !ReadMemory(start, selection) || !Consistent(selection) || !selection.index) return {};
    const auto index = selection.index;
    const auto entity = selection.entries[index].entity;
    const auto item = entity == gun.weapon ? Weapon(entity) : std::nullopt;
    if (!item || item->id != gun.id || !Offered(wheel, index, *item)) return {};

    const auto confirmed = PlayersGun(player, tables);
    std::array<std::uint32_t, 2> indices;
    if (!confirmed || confirmed->weapon != gun.weapon || confirmed->id != gun.id || confirmed->state != gun.state ||
        Locate(player, tables) != parts || InactiveWheel(tables.selector) != wheel ||
        !ReadMemory(start + offsetof(Selection, index), indices) || indices[0] != index || indices[1] != selection.selected ||
        Pointer(start + index * sizeof(Entry) + offsetof(Entry, entity)) != entity) return {};
    return index;
}

std::optional<core::Gear> PlacementTool(const Gun& gun) noexcept {
    const auto item = Weapon(gun.weapon);
    if (!item || !gun.id || item->id != gun.id || GripOf(gun) == WeaponGrip::Grenade) return {};
    return BuilderGear(*item);
}

std::optional<unsigned> HeldEquipmentSlot(Address player, const GunTables& tables, Gun held) noexcept {
    const auto parts = Locate(player, tables);
    if (!parts.inventory || !held.weapon || !held.id) return {};
    const auto entries = parts.inventory + kEntries;
    const auto index_at = entries + offsetof(Selection, index);
    unsigned index = 0, again = 0;
    if (!ReadMemory(index_at, index) || !index || index >= kSlots ||
        Pointer(entries + sizeof(Entry) * index + offsetof(Entry, entity)) != held.weapon) return {};
    const auto confirm = PlayersGun(player, tables);
    if (!confirm || confirm->weapon != held.weapon || confirm->id != held.id ||
        !ReadMemory(index_at, again) || again != index || Locate(player, tables) != parts) return {};
    return index;
}

bool Carries(Address player, const GunTables& tables, const Gun& gun) noexcept {
    const auto parts = Locate(player, tables);
    Selection selection;
    if (!gun.weapon || !parts.inventory || !ReadMemory(parts.inventory + kEntries, selection)) return false;
    std::uint16_t id = 0;
    return std::ranges::any_of(selection.entries, [&](const Entry& entry) { return entry.entity == gun.weapon; }) &&
           ReadMemory(gun.weapon + kWeaponId, id) && id == gun.id;
}

Address PccInventoryOwner(Address player, const GunTables& tables, Gun held) noexcept {
    if (PlacementTool(held) != core::Gear::Cqp || !HeldEquipmentSlot(player, tables, held)) return 0;
    const auto parts = Locate(player, tables);
    return parts.inventory == Pointer(player + kPlayersInventory) ? parts.inventory : 0;
}

GunTrade TradeLongGun(Address player, const GunTables& tables, Address inventory, const GunMaker& make,
                      std::uint16_t from, std::uint16_t to, Address previous) noexcept {
    const auto parts = Locate(player, tables);
    const auto start = inventory + kEntries;
    Selection selection;
    std::uint8_t state = 0;
    Address in_use = 0;
    char changed = 0;
    if (!make.empty || !make.fill || !to || !inventory || parts.inventory != inventory ||
        Pointer(player + kPlayersInventory) != inventory || !InactiveWheel(tables.selector) ||
        !ReadMemory(parts.plugin + kState, state) || state || !ReadMemory(parts.plugin + kInUse, in_use) || in_use ||
        !ReadMemory(start, selection) || !Consistent(selection) || selection.index || !Writable(start) ||
        !ReadMemory(inventory + kSlotsChanged, changed)) return {};
    unsigned place = 0;
    std::uint16_t was = 0;
    for (unsigned i = 1; i < kSlots; ++i) {
        const auto entity = selection.entries[i].entity;
        const auto item = Weapon(entity);
        if (!item) continue;
        // On the way back he may carry a second gun of the old model. It must not keep the given one in its slot (S035, 22:26:21).
        if (item->id == to && !from) return {GunTrade::Carried};
        // The gun that a trial was given may be a pistol: only the first one that makes room has to be a long gun.
        if (place || (from ? item->id != from || entity != previous : GearOf(entity, *item) != core::Gear::LongGun)) continue;
        place = i;
        was = item->id;
    }
    if (!place) return {GunTrade::NoGun};
    const auto slot = start + place * sizeof(Entry);
    make.empty(reinterpret_cast<void*>(slot));
    make.fill(reinterpret_cast<void*>(slot), to);
    Mark(inventory + kSlotsChanged, changed, 1);  // the script call raises it too, for the rest of this update
    const auto entity = Pointer(slot + offsetof(Entry, entity));
    const auto made = Weapon(entity);
    if (!made || made->id != to) return {GunTrade::Failed, was};
    return {GunTrade::Done, was, entity};
}

std::optional<BuilderUnits> ReadBuilderUnits(Address weapon, const GunTables& tables) noexcept {
    if (!weapon || tables.selector <= kSelectorGlobal) return {};
    const auto base = tables.selector - kSelectorGlobal;
    if (Pointer(weapon) != base + kWeaponTable) return {};
    const auto behavior = Pointer(weapon + 0x21C0), table = Pointer(behavior);
    if (!table || Pointer(behavior + 0x50) != weapon ||
        Pointer(table + 86 * sizeof(Address)) != base + 0x200C5C0 ||
        Pointer(table + 81 * sizeof(Address)) != base + 0x202AA60 ||
        Pointer(table + 82 * sizeof(Address)) != base + 0x202AB90) return {};
    const auto mode = Pointer(behavior + 0x5B0);
    const auto params = mode ? Pointer(mode + 8) : 0;
    if (!params || Pointer(params) != base + kAmmoParameterTable) return {};

    std::array<std::uint32_t, 2> counts{}, current{};
    std::array<std::uint8_t, 2> infinite{};
    std::uint32_t capacity = 0;
    if (!ReadMemory(behavior + 0x624, counts) || !ReadMemory(params + 0xD8, capacity) || counts[0] > capacity ||
        !ReadMemory(params + 0x154, infinite) || infinite[0] > 1 || infinite[1] > 1 ||
        Pointer(weapon + 0x21C0) != behavior || Pointer(behavior + 0x5B0) != mode || Pointer(mode + 8) != params ||
        !ReadMemory(behavior + 0x624, current) || current != counts) return {};
    return BuilderUnits{counts[0], counts[1], !infinite[0] && !infinite[1]};
}

std::optional<BuilderInventory> ReadBuilderInventory(Address player, const GunTables& tables) noexcept {
    using Inventory = BuilderInventory;
    const auto parts = Locate(player, tables);
    Selection selection;
    if (!parts.inventory || !ReadMemory(parts.inventory + kEntries, selection) || !Consistent(selection)) return {};
    const auto wheel = InactiveWheel(tables.selector);
    Inventory result{};
    result.selector_available = wheel != 0;
    result.units.fill(BuilderUnits{0, 0, true});
    std::array<Address, kSlots> seen{};
    std::array<bool, kSlots> available{};
    unsigned count = 0;
    for (unsigned slot = 1; slot < kSlots; ++slot) {
        const auto entity = selection.entries[slot].entity;
        const auto item = Weapon(entity);
        if (!item || item->id < Inventory::kFirst || item->id > Inventory::kLast || !BuilderGear(*item)) continue;
        const auto index = item->id - Inventory::kFirst;
        const auto entry = std::find(seen.begin(), seen.begin() + count, entity);
        const auto seen_index = static_cast<std::size_t>(entry - seen.begin());
        if (seen_index == count) {
            seen[count++] = entity;
            ++result.carried[index];
            if (auto& total = result.units[index]; total) {
                if (const auto units = ReadBuilderUnits(entity, tables)) {
                    total->loaded += units->loaded;
                    total->reserve += units->reserve;
                    total->finite = total->finite && units->finite;
                } else total.reset();
            }
        }
        if (!available[seen_index] && Offered(wheel, slot, *item)) {
            available[seen_index] = true;
            ++result.offered[index];
        }
    }
    Selection after;
    if (Locate(player, tables) != parts || InactiveWheel(tables.selector) != wheel ||
        !ReadMemory(parts.inventory + kEntries, after) || !Consistent(after)) return {};
    for (unsigned slot = 1; slot < kSlots; ++slot)
        if (selection.entries[slot].entity != after.entries[slot].entity) return {};
    return result;
}

core::GearList GunSelector::Preview(Address player, const GunTables& tables, const HandState* hands, unsigned page,
                                    core::GearTab tab) noexcept {
    Dismiss();
    if (page > (kSlots - 2) / core::GearList::kMax) return {};
    if (!hands || hands->action != 1 || !(hands->flags[0] & kSubjectCamera) || hands->cargo[0] || hands->cargo[1] ||
        down_ || player != player_) return {};
    const auto parts = Locate(player, tables);
    const auto wheel = InactiveWheel(tables.selector);
    if (!parts.inventory || parts.inventory != inventory_ || !wheel) return {};
    Selection selection;
    std::uint8_t state = 0;
    Address in_use = 0;
    if (!ReadMemory(parts.inventory + kEntries, selection) || !Consistent(selection) ||
        !ReadMemory(parts.plugin + kState, state) || !ReadMemory(parts.plugin + kInUse, in_use) ||
        WeaponOut(*hands) != (selection.index != 0)) return {};
    const auto current = selection.entries[selection.index].entity;
    if (selection.index ? state != 2 || !current || in_use != current + kHandleOffset : state || in_use) return {};
    core::GearList rows;
    rows.page = page;
    rows.tab = tab;
    rows.in_hand = selection.index != 0;
    unsigned skip = page * rows.kMax;
    for (unsigned i = 1; i < kSlots; ++i) {
        const auto entity = selection.entries[i].entity;
        const auto item = Weapon(entity, true);
        if (!item) continue;
        const auto kind = GearOf(entity, *item);
        const bool builder = kind && *kind >= core::Gear::Cqp;
        if (!kind || builder != (tab == core::GearTab::Tools)) continue;
        if (!Offered(wheel, i, *item)) {
            if (const auto free = std::ranges::find(rows.kept_back, 0); free != rows.kept_back.end()) *free = item->id;
            continue;
        }
        std::array<char, core::kRowText> name{};
        if (kind == core::Gear::Item && !(name = NameOf(entity, selection.entries[i].piece, tables.text))[0]) {
            if (const auto free = std::ranges::find(rows.nameless, 0); free != rows.nameless.end()) *free = item->id;
            continue;
        }
        if (skip) {
            --skip;
            continue;
        }
        if (rows.count == rows.kMax) {
            rows.more = true;
            break;
        }
        preview_[rows.count] = {i, entity, item->id, item->category, *kind};
        const auto detail = item->category == kFirearm || kind == core::Gear::Item ? item->detail : std::uint8_t{0};
        const bool empty = kind == core::Gear::Grenade && GrenadesGone({entity, 0, item->id});
        rows.rows[rows.count++] = {static_cast<std::uint8_t>(i), *kind, i == selection.index, item->id, 0, detail, empty,
                                      !selection.index && selection.entries[i].piece && MayLeave(wheel, i, *item)};
        rows.rows[rows.count - 1].text = name;
    }
    wheel_ = wheel;
    current_ = current;
    index_ = selection.index;
    selected_ = selection.selected;
    offered_ = rows.count;
    return rows;
}

std::optional<GunSelector::Packed> GunSelector::TakePacked(Address player, const GunTables& tables, const HandState* hands,
                                                           unsigned slot) noexcept {
    const auto offered = offered_;
    Dismiss();
    if (!hands || hands->action != 1 || !(hands->flags[0] & kSubjectCamera) || hands->cargo[0] || hands->cargo[1] ||
        WeaponOut(*hands) || !slot || slot >= kSlots || player != player_) return {};
    const auto parts = Locate(player, tables);
    const auto wheel = InactiveWheel(tables.selector);
    Selection selection;
    if (!parts.inventory || parts.inventory != inventory_ || !wheel || wheel != wheel_ ||
        !ReadMemory(parts.inventory + kEntries, selection) || !Consistent(selection) || selection.index) return {};
    const auto end = preview_.begin() + offered;
    const auto row = std::find_if(preview_.begin(), end, [slot](const Offer& offer) { return offer.slot == slot; });
    const auto& entry = selection.entries[slot];
    const auto item = Weapon(entry.entity);
    if (row == end || entry.entity != row->entity || !item || item->id != row->id || item->category != row->category ||
        !MayLeave(wheel, slot, *item)) return {};
    const auto id = PieceId(entry.piece);
    if (id == kNoPiece) return {};
    return Packed{entry.piece, id};
}

bool GunSelector::SelectOnPress(Address player, const GunTables& tables, const HandState* hands, bool advance,
                                unsigned confirmed_slot) noexcept {
    const auto offered = offered_;
    if (confirmed_slot) Dismiss();
    const bool was_down = down_;
    down_ = true;  // after any gap, wait for a release before taking a press
    if (!hands || hands->action != 1 || !(hands->flags[0] & kSubjectCamera) || hands->cargo[0] || hands->cargo[1]) {
        Dismiss();
        return false;
    }
    const auto parts = Locate(player, tables);
    std::array<std::uint32_t, 3> words;
    if (!parts.buttons || !ReadMemory(parts.buttons + kPressWords, words)) {
        Dismiss();
        return false;
    }
    down_ = (words[0] & 0x800) || (words[2] & 0x10000000);
    if (player != player_ || parts.inventory != inventory_) {
        player_ = player;
        inventory_ = parts.inventory;
        remembered_ = 0;
        Dismiss();
        return false;
    }
    // Never let physical D-pad or keyboard input confirm a highlighted wrist item, or
    // let a refused confirmation fall through to the ordinary draw and stow path.
    if (down_ && offered) {
        Dismiss();
        return false;
    }
    if (was_down || (confirmed_slot ? !offered || advance || down_ : !down_)) return false;
    const auto wheel = InactiveWheel(tables.selector);
    if (!wheel) return false;

    Selection selection;
    std::uint8_t state = 0;
    Address in_use = 0;
    const auto start = parts.inventory + kEntries;
    if (!ReadMemory(parts.plugin + kState, state) || !ReadMemory(parts.plugin + kInUse, in_use) ||
        !ReadMemory(start, selection) || !Consistent(selection)) return false;
    const auto index = selection.index;
    const auto entity = selection.entries[index].entity;
    if (WeaponOut(*hands) != (index != 0)) return false;
    unsigned next = 0;
    std::optional<Item> away;
    if (index) {
        // Ready or aimed. Never interfere with the game's draw, firing, reload or holster.
        if ((state != 2 && state != 4) || in_use != entity + kHandleOffset) return false;
        away = Weapon(entity);
        if (!away) return false;
    } else if (state || in_use) return false;
    if (confirmed_slot) {
        if (confirmed_slot >= kSlots || index == confirmed_slot || state == 4 || wheel != wheel_ ||
            index != index_ || selection.selected != selected_ || current_ != entity) return false;
        for (unsigned i = 0; i < offered; ++i) {
            const auto& row = preview_[i];
            if (row.slot != confirmed_slot) continue;
            if (selection.entries[row.slot].entity != row.entity || (index && row.entity == entity)) return false;
            const auto item = Weapon(row.entity);
            if (!item || item->id != row.id || item->category != row.category || GearOf(row.entity, *item) != row.kind ||
                (row.kind == core::Gear::Grenade && GrenadesGone({row.entity, 0, row.id}))) return false;
            next = row.slot;
            break;
        }
    }
    if (confirmed_slot || !index || advance) {
        if (!confirmed_slot) next = Choose(selection, wheel, remembered_, remembered_id_, advance);
        if (!next) return false;
        const auto item = Weapon(selection.entries[next].entity);
        if (!item || !Offered(wheel, next, *item)) return false;
    }
    std::uint8_t current = 0;
    Address handle = 0;
    if (Locate(player, tables) != parts || InactiveWheel(tables.selector) != wheel || !ReadMemory(parts.plugin + kState, current) ||
        current != state || !ReadMemory(parts.plugin + kInUse, handle) || handle != in_use ||
        !Move(start, selection, next)) return false;
    if (away && (away->category == 1 || away->category == 5) && GearOf(entity, *away) != core::Gear::Grenade) {
        remembered_ = entity;
        remembered_id_ = away->id;
    }
    return true;
}

std::optional<PackedGun> GunOfPiece(Address player, const GunTables& tables, Address piece) noexcept {
    const auto parts = Locate(player, tables);
    Selection selection;
    if (!piece || !parts.inventory || !ReadMemory(parts.inventory + kEntries, selection)) return {};
    for (unsigned i = 1; i < kSlots; ++i) {
        const auto& entry = selection.entries[i];
        const auto item = entry.piece == piece ? Weapon(entry.entity) : std::nullopt;
        const auto kind = item ? GearOf(entry.entity, *item) : std::nullopt;
        if (kind == core::Gear::Firearm || kind == core::Gear::Pistol || kind == core::Gear::LongGun) return PackedGun{entry.entity, item->id};
    }
    return {};
}

bool GunSelector::Draw(Address player, const GunTables& tables, const HandState* hands, const PackedGun& gun) noexcept {
    for (unsigned page = 0;; ++page) {
        const auto rows = Preview(player, tables, hands, page);
        for (unsigned i = 0; i < offered_; ++i)
            if (preview_[i].entity == gun.weapon && preview_[i].id == gun.id) return SelectOnPress(player, tables, hands, false, preview_[i].slot);
        if (!rows.more) break;
    }
    Dismiss();
    return false;
}

std::optional<EquipmentCatalog> ReadEquipmentCatalog(Address player, const GunTables& tables) noexcept {
    const auto parts = Locate(player, tables);
    const auto wheel = InactiveWheel(tables.selector);
    if (!parts.inventory) return {};
    const auto read = [&]() -> std::optional<EquipmentCatalog> {
        constexpr Address kCount = 5, kToRow = 7, kToSlot = 0xE7, kFirst = 0x1C8, kStride = 0x118;
        Selection selection{};
        if (!ReadMemory(parts.inventory + kEntries, selection) || !Consistent(selection)) return {};
        EquipmentCatalog catalog;
        catalog.selected = selection.index;
        catalog.remembered = selection.selected;
        catalog.inventory_complete = true;
        bool carried = false;
        for (unsigned i = 1; i < catalog.slots.size(); ++i) {
            auto& slot = catalog.slots[i];
            const auto entity = selection.entries[i].entity;
            if (!entity) continue;
            carried = slot.present = true;
            const auto params = Pointer(entity + kWeaponParameter);
            std::uint16_t model = 0;
            std::uint8_t category = 0, detail = 0, grenade = 0, two_hands = 0;
            if (ReadMemory(entity + kWeaponId, model)) slot.model = model;
            if (params && ReadMemory(params + kWeaponCategory, category)) slot.category = category;
            if (params && ReadMemory(params + 0x3A, detail)) slot.detail = detail;
            if (params && ReadMemory(params + 0x1D9, grenade) && grenade <= 1) slot.grenade = grenade != 0;
            if (slot.model && params) slot.grip = GripOf({entity, 0, *slot.model});
            if (slot.model && slot.grenade == true) {
                const Gun carried_grenade{entity, 0, *slot.model};
                slot.grenade_stock = ReadGrenadeStock(carried_grenade);
                slot.stored_grenade_stock = ReadStoredGrenadeStock(carried_grenade);
            }
            if (!slot.category || !slot.model || !slot.detail || !slot.grenade ||
                (category == 1 && (!ReadMemory(params + 0x1EB, two_hands) || two_hands > 1))) catalog.inventory_complete = false;
        }
        std::uint8_t count = 0;
        if (!wheel || !ReadMemory(wheel + kCount, count) || count > catalog.rows.size()) return catalog;
        catalog.count = count;
        catalog.selector_read = true;
        catalog.complete = catalog.inventory_complete && (count || !carried);
        for (unsigned i = 0; i < count; ++i) {
            const auto at = wheel + kFirst + i * kStride;
            auto& row = catalog.rows[i];
            std::uint8_t slot = 0, category = 0, forward = 0;
            std::uint16_t model = 0;
            if (ReadMemory(at + 2, model)) row.model = model;
            if (ReadMemory(at + 4, category)) row.category = category;
            if (ReadMemory(wheel + kToSlot + i, slot)) row.slot = slot;
            if (row.slot && slot < kToSlot - kToRow && ReadMemory(wheel + kToRow + slot, forward)) row.reverse = forward;
            using enum CatalogRowState;
            if (!row.slot || !row.model || !row.category) row.state = Unread;
            else if (slot >= kToSlot - kToRow) row.state = Conflict;
            else if (!row.reverse) row.state = Unread;
            else if (forward != i) row.state = Conflict;
            else if (slot >= catalog.slots.size()) row.state = NonInventory;
            else {
                const auto& source = catalog.slots[slot];
                if (!source.present && !model && !category) row.state = Empty;
                else if (source.present && (!source.model || !source.category)) row.state = Unread;
                else if (source.present && source.model == row.model && source.category == row.category) row.state = Inventory;
                else row.state = Conflict;
            }
            row.mapped = row.state == Empty || row.state == Inventory;
            if (row.state == Inventory) row.equip = Offered(wheel, slot, {model, category});
            if (!row.mapped) catalog.complete = false;
        }
        return catalog;
    };
    const auto catalog = read();
    if (!catalog || catalog != read() || parts != Locate(player, tables) || wheel != InactiveWheel(tables.selector)) return {};
    return catalog;
}

}  // namespace decima
