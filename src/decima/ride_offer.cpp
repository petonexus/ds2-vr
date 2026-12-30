#include "decima/ride_offer.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "decima/hand_cargo.h"
#include "decima/hand_state.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr std::size_t kOperator = 0x56E0, kController = 0x5658, kAction = 0x7548;
constexpr unsigned kRide = 168;  // EDSFunction Common_RideAndGetOff
constexpr unsigned kTakeApart = 158;  // under Start
constexpr unsigned kAccess = 191, kActionButton = 192;  // X on the measured controller profile
constexpr std::size_t Record(unsigned function) { return 0x48870 + function * 0x4D0; }
constexpr std::size_t kRecord = Record(kRide);
constexpr std::size_t kPadController = 0x25068, kUpdating = 0x2510E;
constexpr std::size_t kPluginController = 0x28, kPluginPad = 0x60;
using RecordBytes = std::array<std::byte, 0xE0>;

template <class T>
T Field(const RecordBytes& record, std::size_t offset) {
    T value;
    std::memcpy(&value, record.data() + offset, sizeof value);
    return value;
}

constexpr std::size_t Chosen(unsigned function) { return 0x25140 + function * 0xD8; }

// An action plugin may publish a candidate that loses to another action on
// the same button. Check the actual pad selection before giving instructions.
bool Selected(Address pad, unsigned function, const RecordBytes& offer) {
    RecordBytes chosen{};
    if (!ReadMemory(pad + Chosen(function), chosen.data(), 0x50)) return false;
    for (const auto offset : {4, 8, 0x4C})
        if (Field<unsigned>(chosen, offset) != Field<unsigned>(offer, offset)) return false;
    for (const auto offset : {1, 0x10, 0x16, 0x17})
        if (Field<std::uint8_t>(chosen, offset) != Field<std::uint8_t>(offer, offset)) return false;
    return true;
}

RideOffer Location(Address player, Address pad, unsigned function, const RideTables& tables) {
    using enum RideAction;
    RecordBytes r{};
    const auto at = pad + Record(function);
    if (!ReadMemory(at, r)) return {Unavailable};
    const auto owner = Field<Address>(r, 0xA8), target = Field<Address>(r, 0xD8);
    const auto key = Field<unsigned>(r, 8), ticket = Field<unsigned>(r, 0x4C);
    if (!owner || !key || !ticket || !target || Field<unsigned>(r, 4) != function || Field<unsigned>(r, 0x54) != 0xB)
        return {};
    Address table = 0, back = 0, controller = 0;
    if (!ReadMemory(owner, table) || table != tables.location) return {};
    if (Field<std::uint8_t>(r, 0x16)) return {Disabled};
    unsigned action = 0;
    if (!ReadMemory(owner + 0x30, back) || back != player || !ReadMemory(owner + kPluginPad, back) || back != pad ||
        !ReadMemory(player + kController, controller) || !controller || !ReadMemory(controller, table) || table != tables.controller ||
        !ReadMemory(owner + kPluginController, back) || back != controller || !ReadMemory(pad + kPadController, back) ||
        back != controller || !ReadMemory(controller + kAction, action) || action != 1 ||
        !ButtonListed(controller, function, Field<std::uint8_t>(r, 1)) || !Selected(pad, function, r)) return {Unavailable};

    // A use location can represent many unrelated activities. Match both
    // the data's icon ID and the button record published from that icon.
    Address resource = 0, ui = 0;
    unsigned binding = 0, style = 0, icon = 0;
    std::uint8_t label = 0;
    if (!ReadMemory(target + 0x40, resource) || !resource || !ReadMemory(resource + 0xB0, ui) || !ui ||
        !ReadMemory(ui + 0x24, binding) || binding != function || !ReadMemory(ui + 0x28, style) ||
        !ReadMemory(ui + 0x2C, label)) return {Unavailable};
    if ((label != 8 && label != 9 && label != 141) || style > 1) return {};
    if (!ReadMemory(pad + 0xB6844 + label * 4, icon) || icon != key ||
        Field<std::uint8_t>(r, 0x10) != style || Field<std::uint8_t>(r, 0x17) != 1 - style) return {Unavailable};
    // The engine can replace a target without changing its ticket.
    unsigned settled = 0;
    std::uint8_t updating = 0;
    if (!ReadMemory(at + 0xD8, back) || back != target || !ReadMemory(at + 0x4C, settled) || settled != ticket ||
        !ReadMemory(pad + kUpdating, updating) || updating) return {Unavailable};
    if (label == 8) return {style ? Construction : ConstructionTap, ticket, target};
    return {style ? Terminal : TerminalTap, ticket, target};
}

// What a tap of the action button would start now on foot, if this plugin offers it with this key and the pad has selected it.
std::optional<RecordBytes> ActionTap(Address player, Address pad, const RideTables& tables, Address plugin, unsigned key) {
    constexpr auto at = Record(kActionButton);
    RecordBytes record{};
    if (!plugin || !ReadMemory(pad + at, record)) return {};
    const auto owner = Field<Address>(record, 0xA8);
    if (Field<unsigned>(record, 4) != kActionButton || Field<unsigned>(record, 8) != key ||
        Field<std::uint8_t>(record, 0x10) || Field<std::uint8_t>(record, 0x16) || !owner || !Field<unsigned>(record, 0x4C)) return {};
    Address table = 0, back = 0, controller = 0;
    unsigned action = 0;
    if (!ReadMemory(owner, table) || table != plugin ||
        !ReadMemory(owner + 0x30, back) || back != player || !ReadMemory(owner + kPluginPad, back) || back != pad ||
        !ReadMemory(player + kController, controller) || !controller || !ReadMemory(controller, table) || table != tables.controller ||
        !ReadMemory(owner + kPluginController, back) || back != controller || !ReadMemory(pad + kPadController, back) ||
        back != controller || !ReadMemory(controller + kAction, action) || action != 1 ||
        !ButtonListed(controller, kActionButton, Field<std::uint8_t>(record, 1))) return {};

    RecordBytes stable{};
    if (!Selected(pad, kActionButton, record) || !ReadMemory(pad + at, stable) || stable != record) return {};
    return record;
}

RideOffer Ladder(Address player, Address pad, const RideTables& tables) {
    constexpr unsigned kClimbLadder = 0x4A;
    const auto record = ActionTap(player, pad, tables, tables.elude, kClimbLadder);
    const auto target = record ? Field<std::uint64_t>(*record, 0xC8) : 0;
    if (!target || target == UINT64_MAX) return {};
    return {RideAction::LadderTap, Field<unsigned>(*record, 0x4C), target};
}

RideOffer Vehicle(Address player, Address pad, const RideTables& tables) {
    Address table = 0;
    RecordBytes record{};
    if (!ReadMemory(pad + kRecord, record)) return {RideAction::Unavailable};
    // Match the selected action, not a nearby vehicle, a candidate waiting for
    // arbitration, the player's exit action or a request that has already fired.
    const auto owner = Field<Address>(record, 0xA8);
    const auto token = Field<std::uint32_t>(record, 0x4C);
    const auto target = Field<std::uint64_t>(record, 0xC8);
    const auto key = Field<unsigned>(record, 8), vehicle = Field<unsigned>(record, 0x60);
    if (Field<unsigned>(record, 4) != kRide || !owner || !token || !target || target == UINT64_MAX ||
        Field<unsigned>(record, 0x58) != 0x03965574 || Field<unsigned>(record, 0xB8) != 1) return {};
    Address controller = 0, back = 0;
    unsigned action = 0, settled = 0;
    std::uint8_t updating = 0;
    if (!ReadMemory(owner, table) || table != tables.plugin || !ReadMemory(owner + kPluginPad, back) || back != pad ||
        !ReadMemory(player + kController, controller) || !controller || !ReadMemory(controller, table) || table != tables.controller ||
        !ReadMemory(owner + kPluginController, back) || back != controller || !ReadMemory(pad + kPadController, back) ||
        back != controller || !ReadMemory(controller + kAction, action) || action != 1 ||
        !ButtonListed(controller, kRide, Field<std::uint8_t>(record, 1)) ||
        !ReadMemory(pad + kUpdating, updating) || updating || !ReadMemory(pad + kRecord + 0x4C, settled) || settled != token)
        return {RideAction::Unavailable};
    if (Field<std::uint8_t>(record, 0x16)) {
        RideOffer denied{RideAction::Disabled};
        if (key != 5 || (vehicle != 1 && vehicle != 2)) return denied;
        const auto reason = Field<unsigned>(record, 0x5C);
        denied.disabled_reason = reason;
        if (reason != 2 && reason != 5 && reason != 6) return denied;
        RecordBytes stable{};
        const auto at = pad + kRecord;
        if (ReadMemory(at, stable) && stable == record && Selected(pad, kRide, stable))
            denied.cargo_denial = CargoFitDenial{owner, token, target};
        return denied;
    }
    if (Field<std::uint8_t>(record, 0x17) != 1) return {RideAction::Disabled};
    const bool board = vehicle == 3 && key == 0x158;
    if (!board && (key != 5 || (vehicle != 1 && vehicle != 2))) return {};
    if (!Selected(pad, kRide, record)) return {RideAction::Unavailable};
    std::uint64_t current_target = 0;
    if (board && (!ReadMemory(pad + kRecord + 0xC8, current_target) || current_target != target))
        return {RideAction::Unavailable};
    return {board ? RideAction::Board : vehicle == 1 ? RideAction::Truck : RideAction::Motorcycle, token, target};
}

}  // namespace

// The pad rebuilds only records enabled by the current controller page. A previous
// record in a disabled slot is never evidence that X is available now.
bool ButtonListed(Address controller, unsigned function, std::optional<unsigned> published_page) noexcept {
    Address actions = 0, page = 0;
    std::uint8_t index = 9;
    std::uint32_t mask = 0;
    if (!ReadMemory(controller + 0x73A0, actions) || !actions || !ReadMemory(controller + 0x5B40, page)) return false;
    if (page && !ReadMemory(page + 5, index)) return false;
    return index <= 9 && (!published_page || index == *published_page) &&
           ReadMemory(controller + 0x94 + index * 0x30 + (function / 32) * 4, mask) && (mask & (1u << (function % 32)));
}

std::optional<RideTables> ResolveRideTables() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto hands = ResolveHandTables();
    const auto cargo = ResolveCargoTables();
    std::array<Address, 35> slots{};
    const auto plugin = base + 0x325E168;
    if (!hands || !cargo || !ReadMemory(plugin, slots) || slots[1] != base + 0x10047D0 ||
        slots[25] != base + 0x111F9F0 || slots[33] != base + 0x1006310 || slots[34] != base + 0x10079D0) return {};
    const auto location = base + 0x325E7A8;
    const bool sites = ReadMemory(location, slots) && slots[1] == base + 0x102E490 && slots[25] == base + 0x111F9F0 &&
                       slots[33] == base + 0x102D780 && slots[34] == base + 0x102D9A0;
    const auto elude = base + 0x323EDA8;
    const bool ladders = ReadMemory(elude, slots) && slots[1] == base + 0xFC8FD0 && slots[25] == base + 0x111F9F0 &&
                         slots[34] == base + 0xFC89E0;
    const auto step_on = base + 0x325E670;
    const bool steps = ReadMemory(step_on, slots) && slots[1] == base + 0x101DBB0 && slots[25] == base + 0x111F9F0 &&
                       slots[33] == base + 0x101E130 && slots[34] == base + 0x101E170;
    return RideTables{cargo->pad_operator, hands->controller, plugin, sites ? location : 0, ladders ? elude : 0, steps ? step_on : 0};
}

// The edge as a plugin or a sensor of the game keeps it, if it is one before this player.
static std::optional<StepUp> EdgeBefore(Address player, Address edge_at, Address normal_at) noexcept {
    constexpr std::size_t kPosition = 0xE8;
    constexpr double kFar = 3, kLow = -1, kHigh = 5;  // metres from the player's feet, beyond which this is no edge before him
    std::array<double, 3> edge{}, feet{};
    core::Vec3 normal{};
    if (!ReadMemory(edge_at, edge) || !ReadMemory(normal_at, normal) || !ReadMemory(player + kPosition, feet)) return {};
    const double up = edge[2] - feet[2];
    const float level = std::hypot(normal.x, normal.y);
    if (!(std::hypot(edge[0] - feet[0], edge[1] - feet[1]) < kFar) || !(up > kLow && up < kHigh) || !(level > .5f && level < 1.1f)) return {};
    return StepUp{edge, {normal.x / level, normal.y / level, 0}};
}

std::optional<StepUp> ReadStepUp(Address player, const RideTables& tables) noexcept {
    constexpr unsigned kClimbUp = 0x25;
    constexpr std::size_t kEdge = 0x300, kNormal = 0x320;
    Address pad = 0, table = 0;
    std::uint8_t updating = 0;
    if (!player || !ReadMemory(player + kOperator, pad) || !pad || !ReadMemory(pad, table) || table != tables.pad ||
        !ReadMemory(pad + kUpdating, updating) || updating) return {};
    const auto record = ActionTap(player, pad, tables, tables.step_on, kClimbUp);
    if (!record) return {};
    const auto plugin = Field<Address>(*record, 0xA8);
    const auto edge = EdgeBefore(player, plugin + kEdge, plugin + kNormal);
    if (!ReadMemory(pad + kUpdating, updating) || updating) return {};
    return edge;
}

std::optional<StepUp> ReadBarredStepUp(Address player, const RideTables& tables) noexcept {
    constexpr std::size_t kPlugins = 0x73A8, kSensor = 0x38, kFound = 0x72, kEdge = 0x78, kNormal = 0x90;
    constexpr std::size_t kStepOn = 22;            // EDSPlayerActionStateExported, and the plugin's place in the list
    constexpr std::uint32_t kNoClimb = 1u << 14;   // DISABLE_CLIMB_ON_WEAPON_EQUIP, 46, in the second word of the flags
    Address controller = 0, table = 0, plugins = 0, plugin = 0, back = 0, sensor = 0, holder = 0, flags = 0;
    unsigned action = 0;
    std::uint32_t word = 0;
    std::uint8_t found = 0;
    if (!player || !tables.step_on || !ReadMemory(player + kController, controller) || !controller || !ReadMemory(controller, table) ||
        table != tables.controller || !ReadMemory(controller + kAction, action) || action != 1 ||
        !ReadMemory(controller + kPlugins, plugins) || !plugins || !ReadMemory(plugins + kStepOn * 8, plugin) || !plugin ||
        !ReadMemory(plugin, table) || table != tables.step_on || !ReadMemory(plugin + 0x30, back) || back != player ||
        !ReadMemory(plugin + kPluginController, back) || back != controller) return {};
    if (!ReadMemory(plugin + 0x50, holder) || !holder || !ReadMemory(holder + 0x2A8, flags) || !flags ||
        !ReadMemory(flags + 0x5D4, word) || !(word & kNoClimb) ||
        !ReadMemory(plugin + kSensor, sensor) || !sensor || !ReadMemory(sensor + kFound, found) || found != 1) return {};
    return EdgeBefore(player, sensor + kEdge, sensor + kNormal);
}

RideOffer ReadRideOffer(std::uintptr_t player, const RideTables& tables) noexcept {
    Address pad = 0, table = 0;
    std::uint8_t busy = 0;
    if (!player || !ReadMemory(player + kOperator, pad) || !pad || !ReadMemory(pad, table) || table != tables.pad ||
        !ReadMemory(pad + kUpdating, busy) || busy) return {RideAction::Unavailable};
    auto result = Vehicle(player, pad, tables);
    if (tables.location || tables.elude) {
        // X can have more than one function. Ignore a stale or disabled door
        // at a terminal, but do not choose between two live destinations.
        for (const auto function : {kAccess, kActionButton}) {
            auto site = tables.location ? Location(player, pad, function, tables) : RideOffer{};
            if (function == kActionButton && tables.elude && !site.ticket) {
                if (const auto climb = Ladder(player, pad, tables); climb.ticket) site = climb;
            }
            if (site.ticket && result.ticket) return {RideAction::Unavailable};
            if (site.ticket || result.action == RideAction::None) result = site;
        }
    }
    if ((result.ticket || result.cargo_denial) && (!ReadMemory(pad + kUpdating, busy) || busy)) return {RideAction::Unavailable};
    return result;
}

std::optional<TakeApart> ReadTakeApart(Address player, const RideTables& tables) noexcept {
    // A vehicle of any kind, and the third kind has a text of its own (0x10079D0). The game counts in the record that the pad chose.
    constexpr unsigned kText = 0xD4, kOtherText = 0x15B;
    constexpr std::size_t kSeconds = 0x18, kCounted = 0xB0;
    Address pad = 0, controller = 0, table = 0, back = 0;
    std::uint8_t updating = 0;
    RecordBytes record{};
    if (!player || !ReadMemory(player + kOperator, pad) || !pad || !ReadMemory(pad, table) || table != tables.pad ||
        !ReadMemory(player + kController, controller) || !controller || !ReadMemory(controller, table) || table != tables.controller ||
        !ReadMemory(pad + kPadController, back) || back != controller || !ReadMemory(pad + Record(kTakeApart), record)) return {};
    const auto owner = Field<Address>(record, 0xA8);
    const auto key = Field<unsigned>(record, 8);
    const auto seconds = Field<float>(record, kSeconds);
    float counted = 0;
    if (Field<unsigned>(record, 4) != kTakeApart || (key != kText && key != kOtherText) || !Field<unsigned>(record, 0x4C) || !owner ||
        !Field<std::uint8_t>(record, 0x10) || !(seconds > .5f && seconds < 20) || !ReadMemory(owner, table) || table != tables.plugin ||
        !ButtonListed(controller, kTakeApart, Field<std::uint8_t>(record, 1)) || !Selected(pad, kTakeApart, record) ||
        !ReadMemory(pad + Chosen(kTakeApart) + kCounted, counted) || !std::isfinite(counted) ||
        !ReadMemory(pad + kUpdating, updating) || updating) return {};
    return TakeApart{!Field<std::uint8_t>(record, 0x16), std::clamp(counted / seconds, 0.f, 1.f)};
}

std::optional<SelectedInput> ReadInput(Address player, Address pad, Address controller, unsigned function, bool& steady) noexcept {
    RecordBytes record{}, stable{};
    const auto at = pad + Record(function);
    if (!ReadMemory(at, record)) {
        steady = false;
        return {};
    }
    const auto owner = Field<Address>(record, 0xA8);
    const auto ticket = Field<unsigned>(record, 0x4C), key = Field<unsigned>(record, 8);
    Address table = 0, back = 0;
    if (Field<unsigned>(record, 4) != function || !ticket || !key ||
        !ButtonListed(controller, function, Field<std::uint8_t>(record, 1)) || !Selected(pad, function, record)) return {};
    // A selected action still competes for its button when its owner cannot be read.
    if (!owner || !ReadMemory(owner, table) || !table || !ReadMemory(at, stable) || record != stable || !Selected(pad, function, stable) ||
        !ButtonListed(controller, function, Field<std::uint8_t>(stable, 1))) {
        steady = false;
        return {};
    }
    const bool own = ReadMemory(owner + 0x30, back) && back == player && ReadMemory(owner + kPluginPad, back) && back == pad &&
                     ReadMemory(owner + kPluginController, back) && back == controller;
    return SelectedInput{function, key, ticket, Field<std::uint8_t>(record, 0x10) != 0, Field<std::uint8_t>(record, 0x17) != 0,
                         Field<std::uint8_t>(record, 0x16) != 0, table, own, Field<Address>(record, 0xD8)};
}

std::optional<RidePickup> ReadRidePickup(Address player, const RideTables& tables) noexcept {
    // The look at the pieces (0x100A300) leaves the place of the one it chose in its answer, at +0xB0 and with a byte that says so.
    // 0xED6200 and 0xED6750 carry it into the pad's record, 0x40 further on.
    constexpr unsigned kPickup = 247;
    constexpr std::size_t kPlace = 0xF0, kHasPlace = 0x100;
    Address pad = 0, controller = 0, table = 0, back = 0;
    std::uint8_t updating = 0, placed = 0;
    RecordBytes record{}, stable{};
    std::array<float, 3> at{};
    if (!player || !ReadMemory(player + kOperator, pad) || !pad || !ReadMemory(pad, table) || table != tables.pad ||
        !ReadMemory(player + kController, controller) || !controller || !ReadMemory(controller, table) || table != tables.controller ||
        !ReadMemory(pad + kPadController, back) || back != controller) return {};
    const auto offer = pad + Record(kPickup);
    if (!ReadMemory(offer, record) || Field<unsigned>(record, 4) != kPickup || !Field<unsigned>(record, 8) ||
        !Field<unsigned>(record, 0x4C) || !Field<Address>(record, 0xA8) ||
        !ButtonListed(controller, kPickup, Field<std::uint8_t>(record, 1)) || !Selected(pad, kPickup, record) ||
        !ReadMemory(offer + kHasPlace, placed) || placed != 1 || !ReadMemory(offer + kPlace, at) ||
        !std::isfinite(at[0]) || !std::isfinite(at[1]) || !std::isfinite(at[2]) || !ReadMemory(offer, stable) || record != stable ||
        !ReadMemory(pad + kUpdating, updating) || updating) return {};
    return RidePickup{Field<unsigned>(record, 0x4C), Field<std::uint8_t>(record, 0x16) != 0, {at[0], at[1], at[2]}};
}

// The two other world actions on Y in the measured profile (S023). A disabled action or a long hold alone
// cannot take the 120 ms press of either pickup. As for marking, allow at least 300 ms for a long hold.
static bool SharesShortY(Address player, Address pad, Address controller) noexcept {
    for (const unsigned function : {162u, 203u}) {
        bool steady = true;
        const auto other = ReadInput(player, pad, controller, function, steady);
        if (!steady) return true;
        if (!other || other->disabled) continue;
        float seconds = 0;
        if (!other->hold || other->tap || !ReadMemory(pad + Chosen(function) + 0x18, seconds) ||
            !std::isfinite(seconds) || seconds < .3f) return true;
    }
    return false;
}

std::optional<MechanicsOffers> ReadMechanicsOffers(Address player, const RideTables& tables) noexcept {
    // Trials count on the first seven, so a look that catches one of them changing says nothing at all.
    constexpr std::size_t kFirst = 7;
    Address pad = 0, controller = 0, table = 0, back = 0;
    std::uint8_t updating = 0;
    unsigned action = 0;
    if (!player || !ReadMemory(player + kOperator, pad) || !pad || !ReadMemory(pad, table) || table != tables.pad ||
        !ReadMemory(player + kController, controller) || !controller || !ReadMemory(controller, table) || table != tables.controller ||
        !ReadMemory(pad + kPadController, back) || back != controller ||
        !ReadMemory(pad + kUpdating, updating) || updating || !ReadMemory(controller + kAction, action)) return {};
    MechanicsOffers result{{}, action, true, pad, controller};
    for (std::size_t i = 0; i < kInputFunctions.size(); ++i) {
        bool steady = true;
        result.selected[i] = ReadInput(player, pad, controller, kInputFunctions[i].function, steady);
        if (!steady && i < kFirst) return {};
        result.whole = result.whole && steady;
        if (result.selected[i] && ((action == 1 && result.selected[i]->function == 179) ||
                                   (action == 14 && result.selected[i]->function == 247)))
            result.shared_y = SharesShortY(player, pad, controller);
    }
    unsigned after = 0;
    if (!ReadMemory(pad + kUpdating, updating) || updating || !ReadMemory(controller + kAction, after) || after != action ||
        !ReadMemory(player + kOperator, back) || back != pad || !ReadMemory(player + kController, back) || back != controller) return {};
    return result;
}

static const SelectedInput* ShortY(const MechanicsOffers& offers) noexcept {
    constexpr unsigned kY = 115;
    if (!offers.whole || offers.shared_y) return nullptr;
    const SelectedInput* selected = nullptr;
    for (std::size_t i = 0; i < kInputFunctions.size(); ++i) {
        const auto& offer = offers.selected[i];
        if (!offer || kInputFunctions[i].button != kY) continue;
        if (selected || offer->hold || offer->disabled) return nullptr;
        selected = &*offer;
    }
    return selected;
}

bool OnlyCollects(const MechanicsOffers& offers) noexcept {
    const auto* input = ShortY(offers);
    return offers.action == 1 && input && input->function == 179;
}

bool OnlyRidePickup(const MechanicsOffers& offers, const RidePickup& piece) noexcept {
    const auto* input = ShortY(offers);
    return offers.action == 14 && input && input->function == 247 && !piece.refused && piece.ticket && input->ticket == piece.ticket;
}

}  // namespace decima
