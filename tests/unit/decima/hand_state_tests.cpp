#include "decima/hand_state.h"

#include "decima/hand_cargo.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {
using namespace decima;
using Block = std::vector<std::byte>;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "hand state: %s\n", why);
    std::exit(1);
}

void Put(Block& block, std::size_t offset, const auto& value) {
    Check(offset + sizeof value <= block.size(), "the fixture owns the field");
    std::memcpy(block.data() + offset, &value, sizeof value);
}

std::uintptr_t At(const Block& block) { return reinterpret_cast<std::uintptr_t>(block.data()); }

struct Fixture {
    static constexpr HandTables kTables{0x100, 0x200, 0x300};
    static constexpr std::size_t kSlot = 0x1D0;
    Block player = Block(0x57C0), controller = Block(0x7550), parameters = Block(0x600), carrier = Block(0x60);
    Block carried = Block(0x60), slots = Block(3 * kSlot), child = Block(0x60), child_slots = Block(kSlot), children = Block(8);

    Fixture() {
        Put(player, 0x5658, At(controller));
        Put(player, 0x56C8, At(parameters));
        Put(player, 0x56D8, At(carrier));
        Put(carrier, 0, kTables.carrier);
        Put(parameters, 0, kTables.parameters);
        Put(controller, 0, kTables.controller);
        Put(controller, 0x7548, std::int32_t{1});
        Put(carrier, 0x50, At(carried));
        Put(carried, 0x28, std::int32_t{3});
        Put(carried, 0x30, At(slots));
        Put(carried, 0x48, std::int32_t{1});
        Put(carried, 0x50, At(children));
        Put(children, 0, At(child));
        Put(child, 0x28, std::int32_t{1});
        Put(child, 0x30, At(child_slots));
        Put(slots, 0, std::uint8_t{1});  // the backpack
        Put(slots, 0x20, std::uint16_t{40});
        Put(slots, kSlot, std::uint8_t{8});  // the right hand
        Put(slots, 2 * kSlot, std::uint8_t{4});
        Put(child_slots, 0, std::uint8_t{9});  // the left one, on a carrier of its own
    }
    std::optional<HandState> Read() const { return ReadHandState(At(player), kTables); }
};

// Pieces in a slot, one on the other, each with the entity that the game draws for it.
struct Stack {
    Block entry = Block(0x118), list = Block(8), pieces;
    std::vector<Block> all;
    Stack(Block& slots, std::size_t slot, std::vector<std::uintptr_t> drawn) : pieces(8 * drawn.size()) {
        for (std::size_t i = 0; i < drawn.size(); ++i) {
            all.emplace_back(0x100);
            Put(all[i], 0xF8, drawn[i] + 0x20);
            Put(pieces, 8 * i, At(all[i]));
        }
        Put(entry, 0x108, static_cast<std::int32_t>(drawn.size()));
        Put(entry, 0x110, At(pieces));
        Put(list, 0, At(entry));
        Put(slots, slot + 0x10, std::int32_t{1});
        Put(slots, slot + 0x18, At(list));
    }
};

void WhatHisHandsAndLimbsHold() {
    Fixture f;
    std::array<const void*, 16> found{};
    const auto count = [&] { return PiecesAtHand(At(f.player), Fixture::kTables, found); };
    const auto has = [&](std::uintptr_t entity) { return std::ranges::find(found, reinterpret_cast<const void*>(entity)) != found.end(); };
    Check(count() == 0 && PiecesAtHand(0, Fixture::kTables, found) == 0, "nothing there yet");
    const Stack back(f.slots, 0, {0x1000}), right(f.slots, Fixture::kSlot, {0x2000, 0x3000}), left(f.child_slots, 0, {0x4000});
    Check(count() == 3 && has(0x2000) && has(0x3000) && has(0x4000) && !has(0x1000), "a stack in the right hand, a piece in the left");
    std::array<const void*, 16> behind{};
    Check(PiecesOnBack(At(f.player), Fixture::kTables, behind) == 1 && behind[0] == reinterpret_cast<const void*>(0x1000), "and one on his back");
    const Stack limb(f.slots, 2 * Fixture::kSlot, {0x5000});
    for (const auto kind : {kRightArmSlot, kLeftArmSlot, kRightWaistSlot, kLeftWaistSlot}) {
        found = {};
        Put(f.slots, 2 * Fixture::kSlot, kind);
        Check(count() == 4 && has(0x5000) && !has(0x1000), "and the piece that he put on an arm or at his waist");
        for (const int side : {0, 1}) {
            std::array<const void*, 16> arm{};
            const std::size_t there = kind == (side ? kRightArmSlot : kLeftArmSlot);
            Check(PiecesOnArm(At(f.player), side, Fixture::kTables, arm) == there && (!there || arm[0] == reinterpret_cast<const void*>(0x5000)),
                  "each arm is told from the other, the waist and the hands");
        }
        std::array<const void*, 16> waist{};
        Check(PiecesAtWaist(At(f.player), Fixture::kTables, waist) == std::size_t{kind == kRightWaistSlot || kind == kLeftWaistSlot}, "and so is the waist");
    }
    found = {};
    Put(f.slots, 2 * Fixture::kSlot, std::uint8_t{2});
    Check(count() == 3 && !has(0x5000), "not what hangs elsewhere");
    std::array<const void*, 2> few{};
    Check(PiecesAtHand(At(f.player), Fixture::kTables, few) == 2, "never more than there is room for");
}

void ReadTheWornInventory() {
    Fixture f;
    std::array<WornPiece, 3> found{};
    const auto read = [&] { return ReadCarriedPieces(At(f.player), Fixture::kTables, found); };
    const auto empty = read();
    Check(empty.total == 0 && empty.complete, "a completely read empty backpack and arms");

    Stack back(f.slots, 0, {0x1000, 0x2000}), arm(f.slots, 2 * Fixture::kSlot, {0x3000}), left(f.child_slots, 0, {0x4000});
    const auto owned = [](Stack& stack, Block& slots, std::size_t offset, std::uint64_t next_id) {
        Put(slots, offset + 0x24, static_cast<std::uint16_t>(stack.all.size()));
        for (auto& piece : stack.all) {
            Put(piece, 0x18, next_id++);
            Put(piece, 0x98, At(slots) + offset);
        }
    };
    owned(back, f.slots, 0, 10);
    owned(arm, f.slots, 2 * Fixture::kSlot, 12);
    owned(left, f.child_slots, 0, 13);
    const auto full = read();
    Check(full.total == 3 && full.complete && found[0].id == 10 && found[1].id == 11 &&
          found[2].piece == At(arm.all[0]) && found[2].kind == kRightArmSlot, "the hands are outside the worn inventory");
    const auto partial = ReadCarriedPieces(At(f.player), Fixture::kTables, std::span(found).first(2));
    Check(partial.total == 3 && !partial.complete, "the native total survives a short buffer");

    Put(arm.all[0], 0x18, std::uint64_t{10});
    const auto duplicated = read();
    Check(duplicated.total == 3 && !duplicated.complete, "the same identity cannot occupy two worn slots");
    Put(arm.all[0], 0x18, std::uint64_t{12});
    Put(arm.all[0], 0x98, At(f.slots));
    const auto refused = read();
    Check(refused.total == 3 && !refused.complete, "native slot counts do not certify an entry whose owner changed");
    Put(f.children, 0, std::uintptr_t{0});
    const auto inaccessible = read();
    Check(!inaccessible.total && !inaccessible.complete, "an unreadable carrier tree supplies no total");
}

}  // namespace

int main() {
    WhatHisHandsAndLimbsHold();
    ReadTheWornInventory();
    Fixture f;
    auto state = f.Read();
    Check(state && !state->cargo[0] && !state->cargo[1] && state->action == 1, "a full backpack leaves both hands free");
    Put(f.slots, Fixture::kSlot + 0x20, std::uint16_t{4});
    state = f.Read();
    Check(state && !state->cargo[0] && state->cargo[1], "a piece in the right hand");
    Put(f.child_slots, 0x20, std::uint16_t{2});
    Put(f.slots, Fixture::kSlot + 0x20, std::uint16_t{0});
    state = f.Read();
    Check(state && state->cargo[0] && !state->cargo[1], "a piece in the left hand, in a carrier of its own");
    Check(HandSlot(At(f.player), 1, Fixture::kTables) == At(f.slots) + Fixture::kSlot, "the right hand's slot");
    Check(HandSlot(At(f.player), 0, Fixture::kTables) == At(f.child_slots), "the left one's, in a carrier of its own");
    Check(PlayerSlot(At(f.player), 1, Fixture::kTables) == At(f.slots), "the back");
    Check(SlotUnits(PlayerSlot(At(f.player), 1, Fixture::kTables)) == 40 && !SlotUnits(0), "read the used size units only from a valid slot");
    Check(!PlayerSlot(At(f.player), 6, Fixture::kTables), "and no slot of a kind it lacks");
    Check(PlayerCarrier(At(f.player), Fixture::kTables) == At(f.carrier), "the carrier the game's moves take");

    const auto holding = [&] { return HoldingHands(*f.Read()); };
    Check(holding() == std::array{true, false}, "cargo is held");
    Put(f.child_slots, 0x20, std::uint16_t{0});
    Check(holding() == std::array{false, false}, "empty hands are the player's");
    const auto flag = [&](std::size_t number) { Put(f.parameters, 0x5D0 + 4 * (number / 32), std::uint32_t{1} << (number % 32)); };
    const auto clear = [&](std::size_t number) { Put(f.parameters, 0x5D0 + 4 * (number / 32), std::uint32_t{0}); };
    flag(132);
    Check(holding() == std::array{false, true}, "the right strap");
    flag(133);
    Check(holding() == std::array{true, false}, "the left strap");
    clear(133);
    flag(135);
    Check(holding() == std::array{true, false}, "the left held strap still owns its hand without the initial strap flag");
    flag(134);
    Check(holding() == std::array{false, true}, "the right held strap owns its own hand");
    clear(134);
    flag(98);
    Check(holding() == std::array{false, true}, "a drawn weapon is in the right hand");
    clear(98);
    Put(f.controller, 0x7548, std::int32_t{14});
    Check(holding() == std::array{true, true}, "a vehicle takes both hands");
    auto rider = *f.Read();
    Check(HoldingHands(rider, true) == std::array{false, false}, "the board gives empty fingers back to the tracked grips");
    rider.cargo[0] = true;
    Check(HoldingHands(rider, true) == std::array{true, false}, "only the hand with cargo keeps its grasp");
    rider.cargo[0] = false;
    Check(HoldingHands(rider, true) == std::array{false, false}, "no animated grasp remains after stowing a piece");
    rider.action = 35;
    Check(HoldingHands(rider, true) == std::array{true, true}, "even a lingering board report cannot take over a scene");
    Check(!OnZipline(*f.Read()), "the vehicle and zipline actions are distinct");
    Put(f.controller, 0x7548, std::int32_t{15});
    Check(OnZipline(*f.Read()) && holding() == std::array{true, true}, "the native zipline action reserves both hands");
    Put(f.controller, 0x7548, std::int32_t{24});
    Check(holding() == std::array{true, true}, "the ladder action owns both animated hands");
    Put(f.controller, 0x7548, std::int32_t{18});
    Check(holding() == std::array{false, false}, "a blow does not");

    HandState available{.action = 1};
    auto slipping = available;
    slipping.flags[257 / 32] |= 1U << (257 % 32);
    Check(!UnstableBalance(slipping), "a third-person animation does not raise a first-person balance alert");
    slipping.flags[0] |= 1U << 2;
    Check(UnstableBalance(slipping), "the native unstable balance flag raises the first-person alert");
    for (int action : {0, 10, 14, 15, 0x18, 35}) {
        slipping.action = action;
        Check(!UnstableBalance(slipping), "only an on-foot action owns a balance alert");
    }
    Check(!CanGrabFromBack(available, 0), "backpack retrieval requires first person");
    available.flags[0] |= 1U << 2;
    Check(CanGrabFromBack(available, 0) && CanGrabFromBack(available, 1), "a free hand in first person can reach the backpack");
    available.cargo[0] = true;
    Check(!CanGrabFromBack(available, 0) && CanGrabFromBack(available, 1), "the occupied hand cannot take another piece");
    available.cargo[0] = false;
    for (const auto blocked : {98, 132, 133, 134, 135, 137, 138, 255, 257, 317}) {
        auto blocked_state = available;
        blocked_state.flags[blocked / 32] |= 1U << (blocked % 32);
        Check(UnstableBalance(blocked_state) == (blocked == 257), "guards, straps and slipping alone cannot invent a balance warning");
        Check(!CanGrabFromBack(blocked_state, 0) && !CanGrabFromBack(blocked_state, 1),
              "weapon, strap, guard, slip, balance and NO_BACKPACK each block retrieval");
    }
    HandState beside{.action = 1};
    Check(CargoOffered(beside) == std::array{false, false}, "no piece beside the player");
    beside.flags[197 / 32] |= 1U << (197 % 32);
    Check(CargoOffered(beside) == std::array{false, true}, "the right trigger would take a piece");
    beside.flags[197 / 32] = 1U << (198 % 32);
    Check(CargoOffered(beside) == std::array{true, false}, "the left one would");
    HandState applied_support{.action = 1};
    applied_support.flags[0] = 1U << 2;
    applied_support.flags[98 / 32] = 1U << (98 % 32);
    applied_support.flags[135 / 32] = 1U << (135 % 32);
    Check(HoldingHands(applied_support)[0], "a preexisting strap blocks taking a new support grip");
    Check(FirearmSupportHands(applied_support) == std::array{false, true},
          "a strap flag during established weapon support cannot feed back into the left hand pose");
    applied_support.cargo[0] = true;
    Check(FirearmSupportHands(applied_support)[0] && !CanGrabFromBack(applied_support, 0),
          "a real piece still owns the hand, and the mod cannot take cargo in an armed stance");
    applied_support.cargo[0] = false;
    applied_support.flags[0] = 0;
    Check(FirearmSupportHands(applied_support)[0], "third-person strap ownership is unchanged");
    applied_support.flags[0] = 1U << 2;
    applied_support.action = 14;
    Check(FirearmSupportHands(applied_support)[0], "a new riding action always takes the hand back");

    available.action = 14;
    Check(!CanGrabFromBack(available, 0) && !CanGrabFromBack(available, 1), "riding cannot take cargo from the backpack");

    Put(f.carried, 0x28, std::int32_t{100000});
    Check(!f.Read(), "an impossible number of slots is no carrier");
    Put(f.carried, 0x28, std::int32_t{3});
    Put(f.carried, 0x30, std::uintptr_t{0x10});
    Check(!f.Read(), "slots that cannot be read say nothing");
    Put(f.carried, 0x30, At(f.slots));
    Put(f.children, 0, std::uintptr_t{0});
    Check(!PlayerSlot(At(f.player), 1, Fixture::kTables), "reject even a matching slot when a later carrier is unreadable");
    Put(f.children, 0, At(f.child));
    Put(f.carried, 0x30, UINTPTR_MAX - Fixture::kSlot);
    Check(!f.Read(), "a wrapped slot range cannot be mistaken for empty hands");
    Put(f.carried, 0x30, At(f.slots));
    {
        Fixture many;
        many.slots.resize(17 * Fixture::kSlot);
        Put(many.carried, 0x28, std::int32_t{17});
        Put(many.carried, 0x30, At(many.slots));
        Put(many.slots, 16 * Fixture::kSlot, std::uint8_t{8});
        Put(many.slots, 16 * Fixture::kSlot + 0x20, std::uint16_t{3});
        const auto many_hands = many.Read();
        Check(many_hands && many_hands->cargo[1], "a duplicate occupied hand in the last partial batch still counts");
        Check(HandSlot(At(many.player), 1, Fixture::kTables) == At(many.slots) + Fixture::kSlot,
              "a later matching slot never changes which one the game uses");
    }
    Put(f.carrier, 0, std::uintptr_t{0x500});
    Check(!f.Read(), "another type in its place is no carrier");
    Check(!ResolveHandTables(), "only the game has these types");
}
