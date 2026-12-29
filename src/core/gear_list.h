// A bounded view of equipment offered for a quick selection. No game addresses cross to the headset.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>

#include "core/wheel_action.h"

namespace core {

// The release edge used by the game's 8-bit trigger path, in controller units.
inline constexpr float kWheelTriggerReleased = 16.0f / 255;

// A frame is slow as he turns or a place loads. Over a gap of this length the hand at the wheel is still the same hand, and what it
// chose is still chosen.
inline constexpr std::uint64_t kWheelGapMs = 300;
constexpr bool WheelGoesOn(std::uint64_t now, std::uint64_t last) { return now <= last || now - last <= kWheelGapMs; }
// The game alone can stop for longer, as it loads or the card is short of memory, while the headset's frames and the hands go on. The
// open wheel waits that long for the game's word: that he stands there, and the items of a tab. Nothing can be chosen meanwhile.
inline constexpr std::uint64_t kWheelWaitsMs = 1000;
constexpr bool WheelWaits(std::uint64_t now, std::uint64_t last) { return now <= last || now - last <= kWheelWaitsMs; }

enum class Gear {
    Firearm, Pistol, LongGun, Cord, Grenade, MechanicalDog, Boomerang,
    Cqp, Ladder, ClimbingAnchor, ElectricPile, DeployableCover, DeployableTurret, Canteen, Action, Sign, Item,  // Item: a tool that the mod has no hold of its own for
};
enum class GearTab { Weapons, Tools, Projects, Actions, Signs };
// The views of the signs, in the order of A. Latest has all but the calls for help.
enum class SignGroup : std::uint8_t { Latest, Symbols, Places, Fun, Talk, Help, Count };
// Why the game would not put a sign down here. The words for it are the panel's.
enum class SignRefusal : std::uint8_t { None, TooClose, NoPlace, TooMany, OnlineOnly, NotNow };
inline constexpr std::size_t kRowText = 40;

struct GearRow {
    std::uint8_t slot = 0;
    Gear kind = Gear::Firearm;
    bool equipped = false;
    std::uint16_t weapon = 0;  // native model ID, separate from this copy's inventory slot
    std::uint8_t project_category = 0;
    std::uint8_t firearm_detail = 0;  // the game's own class of a firearm or an Item
    bool empty = false;  // a grenade that he has none of. The game still offers it.
    bool takes = false;  // packed, and the piece itself can go into his right hand now
    std::uint8_t water = 0;  // percent, in the canteen
    SignRefusal refusal = SignRefusal::None;  // of a sign, which is `empty` then: it can be lit, and never chosen
    SignGroup group = SignGroup::Latest;      // of a sign
    std::array<char, kRowText> text{};        // the name of a sign or an Item in the language of the game, or empty
    bool operator==(const GearRow&) const = default;
};

struct GearList {
    static constexpr unsigned kMax = 8;
    std::array<GearRow, kMax> rows{};
    unsigned count = 0;
    bool more = false;
    unsigned page = 0;  // zero based, last page can return to the first
    std::optional<GearTab> tab;  // an available tab can have no offers
    bool has_projects = false;
    bool in_hand = false;  // a gun or a tool is out, so none can be carried
    std::array<std::uint16_t, 4> kept_back{};  // model IDs that he carries and the game does not offer now, zero for none. For the log
    std::array<std::uint16_t, 4> nameless{};   // and those left out because the game has no name for them
    SignGroup group = SignGroup::Latest, next_group = SignGroup::Latest;  // of the signs: this view, and the one that A shows next
    bool accepted = false;  // final Poll or Cancel, only after the game accepted an equipment choice
    bool operator==(const GearList&) const = default;
};

// An Open names the tab that it begins with in its slot.
constexpr unsigned SlotOfOpen(GearTab tab) { return static_cast<unsigned>(tab); }
constexpr GearTab TabOfOpen(unsigned slot) { return slot <= static_cast<unsigned>(GearTab::Signs) ? static_cast<GearTab>(slot) : GearTab::Weapons; }

// A press of A goes round: the weapons, the tools, the projects of a held PCC, the actions. The signs open from the actions, and there
// A goes through their own views.
constexpr GearTab NextTab(GearTab tab, bool has_projects) {
    using enum GearTab;
    if (tab == Signs) return Signs;
    return tab == Weapons ? Tools : tab == Tools && has_projects ? Projects : tab == Actions ? Weapons : Actions;
}

// The canteen is no tool of the game's own wheel. It has this slot here, past all of the game's.
inline constexpr std::uint8_t kCanteenSlot = 200;
// It comes last in the tools, on a page of its own when the last one is full.
constexpr void AddCanteen(GearList& list, std::uint8_t percent, bool empty) {
    if (list.tab != GearTab::Tools || list.more) return;
    if (list.count == list.kMax) {
        list.more = true;
        return;
    }
    auto& row = list.rows[list.count++] = {kCanteenSlot, Gear::Canteen};
    row.water = percent, row.empty = empty;
}

// The actions are no items of the game either. Their slots follow the canteen's, in the order of WheelAction.
constexpr std::uint8_t SlotOf(WheelAction action) { return static_cast<std::uint8_t>(kCanteenSlot + static_cast<unsigned>(action)); }
constexpr WheelAction ActionOf(unsigned slot) {
    return slot > kCanteenSlot && slot < SlotOf(WheelAction::Count) ? static_cast<WheelAction>(slot - kCanteenSlot) : WheelAction::None;
}
// The page of the Actions tab: each action that works, and no other.
constexpr GearList ListActions(unsigned page, auto&& works) {
    GearList list;
    list.tab = GearTab::Actions;
    list.page = page;
    unsigned skip = page * GearList::kMax;
    for (unsigned i = 1; i < static_cast<unsigned>(WheelAction::Count); ++i) {
        const auto action = static_cast<WheelAction>(i);
        if (!works(action) || (skip && skip--)) continue;
        if (list.count == list.kMax) {
            list.more = true;
            break;
        }
        list.rows[list.count++] = {SlotOf(action), Gear::Action};
    }
    return list;
}
constexpr GearList ListActions(unsigned page) { return ListActions(page, Works); }

// Read once on the game thread. A null reply means the list is pending. Choose names
// one displayed row by its inventory slot, with zero reserved for no selection. Take names one in the same way, to carry
// the packed piece in the hand instead of getting it ready.
enum class GearAction { Open, Poll, Choose, Cancel, NextPage, SwitchTab, Take };
using GearPort = std::function<std::optional<GearList>(GearAction, unsigned, std::uint64_t)>;

}  // namespace core
