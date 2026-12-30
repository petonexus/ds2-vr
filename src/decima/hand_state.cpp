#include "decima/hand_state.h"

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

// The player's entity keeps its parts here.
constexpr std::size_t kController = 0x5658, kParameters = 0x56C8, kCarrier = 0x56D8;
constexpr std::size_t kAction = 0x7548;          // of the controller
constexpr std::size_t kFlags = 0x5D0;            // of the parameters

// Numbers of EDSPlayerActionFlagExported and EDSPlayerActionStateExported.
constexpr std::size_t kSubjectCamera = 2, kWeaponOut = 98, kRightStrap = 132, kLeftStrap = 133;
constexpr std::size_t kRightStrapHeld = 134, kLeftStrapHeld = 135, kLeftGuard = 137, kRightGuard = 138;
constexpr std::size_t kSlipping = 255, kUnstableBalance = 257, kNoBackpack = 317;
constexpr std::size_t kRightOffered = 197, kLeftOffered = 198;  // PICKUP_READY_BAGGAGE
constexpr int kLadderAction = 0x18;  // DSPlayerEludeActionPlugin begin
constexpr int kRopeAction = 0x0B;  // DSPlayerRopeMoveActionPlugin begin
constexpr std::array kBothHandsActions{10, kRopeAction, 14, 15, 35, kLadderAction};  // climb, rope, vehicle, zipline, sequence, ladder

// What a carrier holds: slots of 0x1D0 bytes with their kind first, and other carriers hanging from it.
constexpr std::size_t kCarried = 0x50, kSlotStride = 0x1D0, kSlotSize = 0x20;
constexpr auto kLeftHand = HandSlotKind(0), kRightHand = HandSlotKind(1);
constexpr std::int32_t kMaxSlots = 256, kMaxChildren = 32;
struct Carried {
    std::byte before[0x28];
    std::int32_t slots;
    std::byte between[4];
    Address first;
    std::byte more[0x48 - 0x38];
    std::int32_t children;
    std::byte padding[4];
    Address child;
};
static_assert(offsetof(Carried, first) == 0x30 && offsetof(Carried, children) == 0x48 && offsetof(Carried, child) == 0x50);

// Read nearby slot headers together. Keep the buffer on this call only, outside the recursive descent.
// No slot address or contents survive the current observation.
bool VisitLocalSlots(const Carried& carried, auto& visit) noexcept {
    constexpr std::size_t kBatch = 8, kPrefix = kSlotSize + sizeof(std::uint16_t);
    std::array<std::byte, (kBatch - 1) * kSlotStride + kPrefix> copy;
    const auto count = static_cast<std::size_t>(carried.slots);
    if (count && (!carried.first || count > (UINTPTR_MAX - carried.first) / kSlotStride)) return false;
    for (std::size_t i = 0; i < count; i += kBatch) {
        const auto n = std::min(kBatch, count - i);
        const auto start = carried.first + i * kSlotStride;
        if (!ReadMemory(start, copy.data(), (n - 1) * kSlotStride + kPrefix)) return false;
        for (std::size_t j = 0; j < n; ++j) {
            const auto at = j * kSlotStride;
            std::uint16_t units;
            std::memcpy(&units, copy.data() + at + kSlotSize, sizeof units);
            visit(start + at, std::to_integer<std::uint8_t>(copy[at]), units);
        }
    }
    return true;
}

// Keep the game's traversal order. A partially readable tree cannot authorize a transfer.
bool VisitSlots(Address address, int depth, auto&& visit) noexcept {
    Carried carried{};
    if (!ReadMemory(address, carried) || carried.slots < 0 || carried.slots > kMaxSlots || carried.children < 0 ||
        carried.children > kMaxChildren || !VisitLocalSlots(carried, visit)) return false;
    if (!depth || !carried.children) return true;
    std::array<Address, kMaxChildren> children;
    const auto count = static_cast<std::size_t>(carried.children);
    if (!ReadMemory(carried.child, children.data(), count * sizeof(Address))) return false;
    for (std::size_t i = 0; i < count; ++i)
        if (!VisitSlots(children[i], depth - 1, visit)) return false;
    return true;
}

bool ReadCarried(Address address, std::array<bool, 2>& hands, int depth) noexcept {
    return VisitSlots(address, depth, [&](Address, std::uint8_t kind, std::uint16_t units) {
        if (units && (kind == kLeftHand || kind == kRightHand)) hands[kind == kLeftHand ? 0 : 1] = true;
    });
}

bool Flag(const HandState& state, std::size_t number) noexcept {
    return (state.flags[number / 32] >> (number % 32) & 1) != 0;
}

// A part of the player, when it is of the type it should be.
Address Part(Address player, std::size_t offset, Address table) noexcept {
    Address part = 0, actual = 0;
    return ReadMemory(player + offset, part) && ReadMemory(part, actual) && actual == table ? part : 0;
}

}  // namespace

std::optional<HandTables> ResolveHandTables() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const HandTables tables{base + 0x327DB30, base + 0x3245590, base + 0x325A130};
    if (!IsPrimaryTable(tables.carrier, base + 0x436E080, 0x1B0) ||
        !IsPrimaryTable(tables.parameters, base + 0x43515B0, 0x7080) ||
        !IsPrimaryTable(tables.controller, base + 0x435EAD0, 0xA530)) return {};
    return tables;
}

std::optional<HandState> ReadHandState(std::uintptr_t player, const HandTables& tables) noexcept {
    const auto carrier = Part(player, kCarrier, tables.carrier), parameters = Part(player, kParameters, tables.parameters);
    const auto controller = Part(player, kController, tables.controller);
    HandState state;
    Address carried = 0;
    if (!carrier || !parameters || !controller || !ReadMemory(carrier + kCarried, carried) || !ReadCarried(carried, state.cargo, 2) ||
        !ReadMemory(controller + kAction, state.action) || !ReadMemory(parameters + kFlags, state.flags)) return {};
    return state;
}

std::optional<StanceState> ReadStance(std::uintptr_t player, const HandTables& tables) noexcept {
    const auto params = Part(player, kParameters, tables.parameters);
    const auto controller = Part(player, kController, tables.controller);
    // The Basic update at 0xFB05C4 writes the requested stance, then 0xFB0E48 commits it.
    constexpr std::size_t kStance = 0x37C;
    std::int32_t action = 0;
    StanceState stance{};
    if (!params || !controller || !ReadMemory(controller + kAction, action) || action != 1 ||
        !ReadMemory(params + kStance, stance) ||
        stance.current > PlayerStance::Crouch || stance.requested > PlayerStance::Crouch ||
        Part(player, kParameters, tables.parameters) != params || Part(player, kController, tables.controller) != controller ||
        !ReadMemory(controller + kAction, action) || action != 1) return {};
    return stance;
}

std::uintptr_t PlayerSlot(std::uintptr_t player, std::uint8_t wanted, const HandTables& tables) noexcept {
    const std::array kinds{wanted};
    std::array<Address, 1> found{};
    return PlayerSlots(player, tables, kinds, found) ? found[0] : 0;
}

bool PlayerSlots(std::uintptr_t player, const HandTables& tables, std::span<const std::uint8_t> kinds,
                 std::span<std::uintptr_t> slots) noexcept {
    if (kinds.size() != slots.size()) return false;
    const auto carrier = Part(player, kCarrier, tables.carrier);
    Address carried = 0;
    if (!carrier || !ReadMemory(carrier + kCarried, carried)) return false;
    std::ranges::fill(slots, Address{0});
    return VisitSlots(carried, 2, [&](Address slot, std::uint8_t kind, std::uint16_t) {
        for (std::size_t i = 0; i < kinds.size(); ++i)
            if (kind == kinds[i] && !slots[i]) slots[i] = slot;
    });
}

std::uintptr_t HandSlot(std::uintptr_t player, int side, const HandTables& tables) noexcept {
    return PlayerSlot(player, HandSlotKind(side), tables);
}

std::optional<std::uint16_t> SlotUnits(std::uintptr_t slot) noexcept {
    std::uint16_t count = 0;
    return slot && ReadMemory(slot + kSlotSize, count) ? std::optional{count} : std::nullopt;
}

std::uintptr_t PlayerCarrier(std::uintptr_t player, const HandTables& tables) noexcept {
    return Part(player, kCarrier, tables.carrier);
}

bool OnLadder(const HandState& state) noexcept { return state.action == kLadderAction; }
bool OnRope(const HandState& state) noexcept { return state.action == kRopeAction; }
std::optional<RopeTables> ResolveRopeTables() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto hands = ResolveHandTables();
    const auto plugin = base + 0x323EA60, play = base + 0x326B3E8;
    std::array<Address, 29> slots;
    Address update = 0;
    if (!hands || !ReadMemory(plugin, slots) || slots[1] != base + 0x1016640 || slots[5] != base + 0x10169C0 ||
        slots[6] != base + 0x1016C30 || slots[28] != base + 0x1017200 ||
        !ReadMemory(play + 15 * sizeof(Address), update) || update != base + 0x1150A00) return {};
    return RopeTables{*hands, plugin, play};
}

std::optional<int> AttachedRopeMode(Address player, const RopeTables& tables, const void* expected_state) noexcept {
    constexpr std::size_t kActions = 0x73A0, kRopePlugin = 0xA8, kLiveState = 0x118, kPlay = 0x180;
    constexpr std::size_t kRopeSim = 0xCA8, kSimPlayer = 0x80, kSimFlags = 0x710, kMode = 0x240;
    const auto at = [](Address address, std::size_t offset = 0) {
        Address pointer = 0;
        return address && ReadMemory(address + offset, pointer) ? pointer : 0;
    };
    if (!player || !tables.plugin || !tables.play) return {};
    const auto controller = Part(player, kController, tables.hands.controller);
    const auto parameters = Part(player, kParameters, tables.hands.parameters);
    const auto actions = at(controller, kActions);
    const auto plugin = at(actions, kRopePlugin);
    const auto state = at(plugin, kPlay);
    const auto rope = at(parameters, kRopeSim);
    std::uint8_t phase = 0, attached = 0;
    int action = 0, mode = 0;
    if ((expected_state && state != reinterpret_cast<Address>(expected_state)) ||
        !controller || !parameters || !plugin || at(plugin) != tables.plugin || at(plugin, 0x28) != controller ||
        !state || at(state) != tables.play || at(state, 0x88) != plugin || at(state, 0x98) != player ||
        at(state, 0xA0) != controller || at(state, 0xA8) != parameters || !rope || at(rope, kSimPlayer) != player ||
        !ReadMemory(rope + kSimFlags, attached) || !(attached & 1) ||
        !ReadMemory(controller + kAction, action) || action != kRopeAction ||
        !ReadMemory(plugin + kLiveState, phase) || phase != 8 ||
        !ReadMemory(state + kMode, mode)) return {};
    int again = 0;
    if (at(player, kController) != controller || at(controller, kActions) != actions ||
        at(actions, kRopePlugin) != plugin || at(plugin, kPlay) != state || at(parameters, kRopeSim) != rope ||
        !ReadMemory(controller + kAction, action) || action != kRopeAction ||
        !ReadMemory(plugin + kLiveState, phase) || phase != 8 || !ReadMemory(state + kMode, again) || again != mode) return {};
    return mode;
}

bool VerticalRope(Address player, const RopeTables& tables) noexcept {
    const auto mode = AttachedRopeMode(player, tables);
    return mode == 1 || mode == 2;
}

bool OnZipline(const HandState& state) noexcept { return state.action == 15; }
bool Hurt(const HandState& state) noexcept { return state.action == 25; }

bool WeaponOut(const HandState& state) noexcept { return Flag(state, kWeaponOut); }

bool UnstableBalance(const HandState& state) noexcept {
    return state.action == 1 && Flag(state, kSubjectCamera) && Flag(state, kUnstableBalance);
}

bool BackpackOn(const HandState& state) noexcept {
    return state.action == 1 && Flag(state, kSubjectCamera) && !Flag(state, kWeaponOut) && !Flag(state, kNoBackpack);
}

std::array<bool, 2> StrapHands(const HandState& state) noexcept {
    return {Flag(state, kLeftStrap) || Flag(state, kLeftStrapHeld), Flag(state, kRightStrap) || Flag(state, kRightStrapHeld)};
}

bool CargoStrikeReady(const HandState& state, std::size_t side) noexcept {
    constexpr std::array<std::size_t, 2> caught{208, 207};
    constexpr std::array<std::size_t, 5> transferring{205, 206, 211, 215, 216};
    return side < state.cargo.size() && state.action == 1 && !WeaponOut(state) && state.cargo[side] &&
           Flag(state, caught[side]) && std::ranges::none_of(transferring, [&](std::size_t flag) { return Flag(state, flag); });
}

bool Cuffed(const HandState& state) noexcept { return Flag(state, 168); }

std::array<bool, 2> GuardHands(const HandState& state) noexcept {
    return {Flag(state, kLeftGuard), Flag(state, kRightGuard)};
}

std::array<bool, 2> CargoOffered(const HandState& state) noexcept {
    return {Flag(state, kLeftOffered), Flag(state, kRightOffered)};
}

static bool BackpackAvailable(const HandState& state, int side) noexcept {
    constexpr std::array occupied{kWeaponOut, kRightStrap, kLeftStrap, kRightStrapHeld, kLeftStrapHeld,
                                  kLeftGuard, kRightGuard, kSlipping, kUnstableBalance, kNoBackpack};
    return state.action == 1 && Flag(state, kSubjectCamera) && (side == 0 || side == 1) &&
           std::ranges::none_of(occupied, [&](std::size_t number) { return Flag(state, number); });
}

bool CanGrabFromBack(const HandState& state, int side) noexcept {
    return BackpackAvailable(state, side) && !state.cargo[side];
}

bool CanStowOnBack(const HandState& state, int side) noexcept {
    return BackpackAvailable(state, side) && state.cargo[side];
}

std::array<bool, 2> HoldingHands(const HandState& state, bool board_pose) noexcept {
    const bool both = !(board_pose && state.action == 14) && std::ranges::find(kBothHandsActions, state.action) != kBothHandsActions.end();
    return {both || state.cargo[0] || Flag(state, kLeftStrap) || Flag(state, kLeftStrapHeld),
            both || state.cargo[1] || Flag(state, kRightStrap) || Flag(state, kRightStrapHeld) || WeaponOut(state)};
}

std::array<bool, 2> FirearmSupportHands(const HandState& state) noexcept {
    auto held = HoldingHands(state);
    if (state.action == 1 && Flag(state, kSubjectCamera) && WeaponOut(state) && !state.cargo[0]) held[0] = false;
    return held;
}

}  // namespace decima
