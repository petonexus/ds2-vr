// A tap of D-pad right in first person, where the game's own weapon selector is off.
#pragma once

#include <cstdint>

#include "core/gear_list.h"
#include "decima/gun_aim.h"
#include "decima/hand_state.h"

namespace decima {

std::optional<core::Gear> PlacementTool(const Gun& gun) noexcept;

struct BuilderUnits {
    std::uint64_t loaded, reserve;
    bool finite;
};
std::optional<BuilderUnits> ReadBuilderUnits(std::uintptr_t weapon, const GunTables& tables) noexcept;

struct BuilderInventory {
    static constexpr unsigned kFirst = 104, kLast = 112;
    std::array<unsigned, kLast - kFirst + 1> carried{}, offered{};
    std::array<std::optional<BuilderUnits>, kLast - kFirst + 1> units{};
    bool selector_available = false;
};
std::optional<BuilderInventory> ReadBuilderInventory(std::uintptr_t player, const GunTables& tables) noexcept;
std::optional<unsigned> HeldEquipmentSlot(std::uintptr_t player, const GunTables& tables, Gun held) noexcept;
// Whether that weapon is still that model and in one of the player's slots, in the hand or not.
bool Carries(std::uintptr_t player, const GunTables& tables, const Gun& gun) noexcept;
std::uintptr_t PccInventoryOwner(std::uintptr_t player, const GunTables& tables, Gun held) noexcept;

// The gun whose packed piece of cargo this is, out of the player's own slots: a firearm, and nothing that he throws or builds with.
struct PackedGun {
    std::uintptr_t weapon = 0;  // compared only against current entries
    std::uint16_t id = 0;
};
std::optional<PackedGun> GunOfPiece(std::uintptr_t player, const GunTables& tables, std::uintptr_t piece) noexcept;

// Read the native offered slot of the exact selected weapon, without taking the selector or changing the inventory.
std::optional<unsigned> OfferedGunSlot(std::uintptr_t player, const GunTables& tables, const Gun& gun) noexcept;

class GunSelector {
public:
    // Only a requested wrist preview reads the item list. A confirmation can use it exactly once.
    core::GearList Preview(std::uintptr_t player, const GunTables& tables, const HandState* hands, unsigned page = 0,
                           core::GearTab tab = core::GearTab::Weapons) noexcept;
    void Dismiss() noexcept { offered_ = 0; }

    // The packed piece of an item of the last preview, for the right hand to carry. Only with empty hands, and while the game
    // itself offers that on the item's row (command 3). Uses the preview up, and changes nothing in the inventory.
    struct Packed {
        std::uintptr_t piece;
        std::uint64_t id;
    };
    std::optional<Packed> TakePacked(std::uintptr_t player, const GunTables& tables, const HandState* hands, unsigned slot) noexcept;

    // Recall a weapon still carried, including the native stored choice. Prefer a firearm on a fresh selection.
    // A fresh press with the left grip held advances instead. A tracking gap requires a release.
    // One selector per session, on the game's thread with the tables checked at startup.
    bool SelectOnPress(std::uintptr_t player, const GunTables& tables, const HandState* hands, bool advance = false,
                       unsigned confirmed_slot = 0) noexcept;
    // This gun, as if the wheel had offered it and he had chosen it, and under the same conditions. Uses a preview up.
    bool Draw(std::uintptr_t player, const GunTables& tables, const HandState* hands, const PackedGun& gun) noexcept;

private:
    struct Offer {
        unsigned slot;
        std::uintptr_t entity;
        std::uint16_t id;
        std::uint8_t category;
        core::Gear kind;
    };
    std::array<Offer, core::GearList::kMax> preview_{};
    unsigned offered_ = 0, index_ = 0, selected_ = 0;
    std::uintptr_t wheel_ = 0, current_ = 0;
    bool down_ = true;
    std::uintptr_t player_ = 0, inventory_ = 0;
    std::uintptr_t remembered_ = 0;  // compared only against current entries, never dereferenced
    std::uint16_t remembered_id_ = 0;
};

}  // namespace decima
