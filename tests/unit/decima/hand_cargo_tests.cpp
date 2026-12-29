#include "decima/cargo_physics.h"
#include "decima/hand_cargo.h"
#include "core/throw_motion.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace {
using namespace decima;
using Block = std::vector<std::byte>;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "hand cargo: %s\n", why);
    std::exit(1);
}

void Put(Block& block, std::size_t offset, const auto& value) {
    Check(offset + sizeof value <= block.size(), "the fixture owns the field");
    std::memcpy(block.data() + offset, &value, sizeof value);
}

template <typename T>
T Get(const Block& block, std::size_t offset) {
    T value{};
    std::memcpy(&value, block.data() + offset, sizeof value);
    return value;
}

std::uintptr_t At(const Block& block) { return reinterpret_cast<std::uintptr_t>(block.data()); }

struct Fixture {
    static constexpr HandTables kHands{0x100, 0x200, 0x300};
    static constexpr CargoTables kCargo{0x400};
    static constexpr std::size_t kSlot = 0x1D0, kPickup = 0x150;
    Block player = Block(0x57C0), pad = Block(0x12DA0), controller = Block(0x7550), carrier = Block(0x60), carried = Block(0x60);
    Block slots = Block(2 * kSlot), holding = Block(0x6F0 + 0x140), left_holding = Block(0x140);
    Block right = Block(kPickup + 0x160), left = Block(kPickup + 0x160);
    std::vector<Block> pieces = std::vector<Block>(3, Block(0x100));

    Fixture() {
        Put(player, 0x56E0, At(pad));
        Put(player, 0x5658, At(controller));
        Put(player, 0x56D8, At(carrier));
        Put(pad, 0, kCargo.pad_operator);
        Put(controller, 0, kHands.controller);
        Put(carrier, 0, kHands.carrier);
        Put(carrier, 0x50, At(carried));
        Put(carried, 0x28, std::int32_t{2});
        Put(carried, 0x30, At(slots));
        Put(slots, 0, std::uint8_t{8});
        Put(slots, kSlot, std::uint8_t{9});

        Put(pad, 0x12D98, std::int32_t{3});
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            Put(pad, 0xD98 + 8 * i, At(pieces[i]));
            Put(pieces[i], 0x18, std::uint64_t{0x0300000000000010 + i});
            Put(pieces[i], 0x40, std::array{1.0 + i, 2.0, 3.0});
            Put(pieces[i], 0x83, std::uint8_t{4});
        }
        Put(pieces[1], 0x98, At(slots));  // on a carrier
        Put(pieces[2], 0x83, std::uint8_t{3});

        for (auto* hand : {&right, &left}) {
            Put(*hand, kPickup + 0x18, At(player));
            for (const std::size_t field : {0x78, 0x80, 0x128, 0x138}) Put(*hand, kPickup + field, kNoPiece);
        }
        Put(right, kPickup + 0x68, std::uint8_t{1});
        Put(right, kPickup + 0x60, At(left) + kPickup);
        Put(left, kPickup + 0x60, At(right) + kPickup);

        Put(holding, 0x6F0 + 0x28, At(player));
        Put(holding, 0x6F0 + 0x70, std::uint8_t{1});
        Put(holding, 0x6F0 + 0xD0, std::uint64_t{0x0300000000000020});
        Put(left_holding, 0x28, At(player));
        Put(left_holding, 0xD0, kNoPiece);
    }
    std::uintptr_t Player() const { return At(player); }
};

struct LookupFixture {
    Block manager = Block(16);
    std::uintptr_t address = At(manager);
    std::array<Block, 2> pieces{Block(0x100), Block(0x100)};
    std::array<Block, 2> entities{Block(0x128), Block(0x128)};
    static constexpr auto id = std::uint64_t{0x0300000000000099};
    static constexpr auto table = std::uintptr_t{0x690};
    bool return_neighbor = false;

    LookupFixture() {
        Put(manager, 0, table);
        Put(manager, 8, this);
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            Put(pieces[i], 0x18, id + i);
            Put(pieces[i], 0xF8, At(entities[i]) + 0x20);
        }
        Pose(0, {1000.125, 3.5, 0.5}, {1, 0, 0}, {0, 1, 0});
        Pose(1, {0, 0, 0}, {1, 0, 0}, {0, 1, 0});
    }

    static std::uintptr_t Find(std::uintptr_t manager_address, const std::uint64_t* wanted) {
        auto& fixture = **reinterpret_cast<LookupFixture**>(manager_address + 8);
        if (fixture.return_neighbor) return At(fixture.pieces[1]);
        if (*wanted < id || *wanted - id >= fixture.pieces.size()) return 0;
        return At(fixture.pieces[*wanted - id]);
    }

    void Pose(std::size_t which, std::array<double, 3> position, core::Vec3 right, core::Vec3 forward) {
        Put(entities[which], 0xE8, position);
        Put(entities[which], 0x100, std::array{right, forward, core::Vec3{0, 0, 1}});
    }

    std::optional<CargoPieceFrame> Read(std::uintptr_t slot = 0) const {
        return ReadCargoPiece({reinterpret_cast<std::uintptr_t>(&address), table, Find}, id, slot);
    }
};

void ObserveThrownPiece() {
    LookupFixture f;
    Block slot(0x24), entry(0x118);
    const auto at = At(slot), piece = At(f.pieces[0]), row = At(entry);
    Put(slot, 0x10, 1);
    Put(slot, 0x18, reinterpret_cast<std::uintptr_t>(&row));
    Put(slot, 0x20, std::uint16_t{1});
    Put(entry, 0x108, 1);
    Put(entry, 0x110, reinterpret_cast<std::uintptr_t>(&piece));
    Put(f.pieces[0], 0x98, at);
    const auto held = f.Read(at);
    Check(held && held->held && held->world.position[0] == 1000.125, "the native entity of this hand's exact piece");
    Check(!f.Read(), "a slot this hand does not own cannot confirm free cargo");

    Put(f.pieces[0], 0x98, std::uintptr_t{0});
    f.Pose(0, {1000.125, 6.5, 1.5}, {0, 1, 0}, {-1, 0, 0});
    const auto flight = f.Read(at);
    Check(flight && !flight->held && flight->world.position[1] == 6.5 && flight->world.right.y == 1,
          "the tracked piece moves and rotates after release even with a different piece nearer the player");
    f.Pose(1, {1000.125, 7.5, 0.0}, {0, -1, 0}, {1, 0, 0});
    Put(f.pieces[0], 0xF8, At(f.entities[1]) + 0x20);
    const auto placed = f.Read(at);
    Check(placed && placed->world.position[2] == 0 && placed->world.right.y == -1,
          "the next lookup reads the current entity instead of a saved pointer");
    Put(f.entities[1], 0x100, core::Vec3{});
    Check(!f.Read(at), "position without a valid orientation is not a pose");
    f.return_neighbor = true;
    Check(!f.Read(at), "the neighbor's ID is checked even when the manager returns its address");
    f.return_neighbor = false;

    Block component(0x4B0);
    Put(component, 0x58, piece);
    Put(component, 0x48, At(f.entities[0]));
    const auto strike = [&](std::uint32_t flags) { return Put(component, 0x4A8, flags), ReadCargoStrike(component.data(), LookupFixture::id); };
    Check(!strike(0x600)->on && !strike(0x600)->hit && strike(0x800)->on && !strike(0x800)->hit && strike(0x1000)->hit && strike(0)->at[1] == 6.5,
          "whether a flying piece still looks for somebody, whether it found him, and where it is");
    Check(!ReadCargoStrike(component.data(), LookupFixture::id + 1) && !ReadCargoStrike(nullptr, LookupFixture::id), "of exactly this piece");

    Block read(16), list(0x30), rows(16), blows[2]{Block(0x28), Block(0x28)};
    Put(read, 3, 1);  // mov r10, [rip + 1]
    Check(!HasThrownBlow(read.data()) && !HasThrownBlow(nullptr), "no list, no thrown blow");
    Put(read, 8, At(list));
    Put(list, 0x20, 2);
    Put(list, 0x28, At(rows));
    Put(rows, 0, At(blows[0]));
    Put(rows, 8, At(blows[1]));
    Put(blows[0], 0x20, std::uint16_t{0x270});
    Put(blows[1], 0x20, std::uint16_t{0x291});
    Check(!HasThrownBlow(read.data()), "nor with other blows alone");
    Put(blows[1], 0x20, std::uint16_t{0x292});
    Check(HasThrownBlow(read.data()), "the game has it");
    Put(list, 0x20, 1);
    Check(!HasThrownBlow(read.data()), "within its count");
    Block player(0x328);
    Put(player, 0x320, std::uint64_t{0x42});
    Check(PlayerHandle(At(player)) == 0x42u && !PlayerHandle(0), "whose throw it is");
    Put(player, 0x320, kNoPiece);
    Check(!PlayerHandle(At(player)), "and nobody's");

    Put(f.manager, 0, std::uintptr_t{0});
    Check(!f.Read(at), "a different live manager table disables the native lookup");
}

}  // namespace

// A thrown piece leaves in the frame that asks for it, unless the game has another plan for the hand or the piece.
void LetsGoNow() {
    static int releases = 0;
    static void* released = nullptr;
    static constexpr std::uint64_t kId = 0x0300000000000020;
    constexpr std::array<std::size_t, 2> kCaught{208, 207};
    const auto release = [](void* holding) { ++releases, released = holding; };
    for (const int side : {0, 1}) {
        Fixture f;
        Block parameters(0x7080);
        auto& block = side ? f.holding : f.left_holding;
        const std::size_t part = side ? 0x6F0 : 0;
        void* const holding = block.data() + part;
        const auto flag = [&](std::size_t number, bool on) {
            const auto at = 0x5D0 + number / 32 * 4;
            const auto word = Get<std::uint32_t>(parameters, at), bit = 1u << number % 32;
            Put(parameters, at, on ? word | bit : word & ~bit);
        };
        const auto lets_go = [&](std::uint64_t id = kId) {
            const int before = releases;
            const bool done = LetGoNow(release, holding, f.Player(), side, id, Fixture::kHands);
            Check(releases == before + (done ? 1 : 0) && (!done || released == holding), "it says whether it released, and only this hand");
            return done;
        };
        const auto only = [&](std::size_t offset, const auto& value, const char* why) {
            const auto kept = Get<std::remove_cvref_t<decltype(value)>>(block, part + offset);
            Put(block, part + offset, value);
            Check(!lets_go(), why);
            Put(block, part + offset, kept);
            Check(lets_go(), "and as soon as that is over it goes");
        };
        Put(parameters, 0, Fixture::kHands.parameters);
        Put(f.player, 0x56C8, At(parameters));
        Put(f.controller, 0x7548, std::int32_t{1});
        Put(f.slots, side ? 0x20 : Fixture::kSlot + 0x20, std::uint16_t{4});
        Put(block, part + 0xD0, kId);
        Put(block, part + 0xCC, std::uint8_t{4});
        flag(kCaught[side], true);
        Check(lets_go(), "asked for, held and nothing else going on");
        Check(!lets_go(kId + 1) && !lets_go(kNoPiece), "never another piece than the one that was thrown");
        only(0xD0, kNoPiece, "nothing in the hand, nothing to release");
        only(0xCC, std::uint8_t{0}, "the game did not take the request");
        only(0xCC, std::uint8_t{6}, "it goes on the back");
        for (const int going : {1, 2, 4}) only(0, static_cast<std::uint8_t>(going), "a put-down that has begun ends in its own way");
        only(0x130, std::uintptr_t{0x1000}, "it goes into a vehicle");
        for (const std::size_t busy : {98, 168, 205, 206, 211, 215, 216}) {
            flag(busy, true);
            Check(!lets_go(), "the game has the hands for something of its own");
            flag(busy, false);
        }
        flag(kCaught[side], false);
        flag(kCaught[1 - side], true);
        Check(!lets_go(), "this hand's holding state does not run, only the other's");
        flag(kCaught[side], true);
        for (const std::int32_t action : {0, 14, 18}) {
            Put(f.controller, 0x7548, action);
            Check(!lets_go(), "not on foot");
        }
        Put(f.controller, 0x7548, std::int32_t{1});
        Put(parameters, 0, std::uintptr_t{0x500});
        Check(!lets_go(), "another type in the parameters' place says nothing");
        Put(parameters, 0, Fixture::kHands.parameters);
        const int before = releases;
        Check(!LetGoNow(nullptr, holding, f.Player(), side, kId, Fixture::kHands) &&
                  !LetGoNow(release, nullptr, f.Player(), side, kId, Fixture::kHands) &&
                  !LetGoNow(release, holding, 0, side, kId, Fixture::kHands) && releases == before, "without its parts it does nothing");
        Check(lets_go(), "and after all that it still can");
    }
}

int main() {
    ObserveThrownPiece();
    LetsGoNow();
    {
        Fixture f;
        auto loose = ReadLoosePieces(f.Player(), Fixture::kCargo);
        Check(loose && loose->count == 1, "only the piece that lies free is listed");
        Check(PieceId(At(f.pieces[0])) == loose->pieces[0].id && PieceId(0) == kNoPiece && PieceId(1) == kNoPiece,
              "the same full 64-bit ID follows a loose or packed item");
        Check(loose->pieces[0].piece == At(f.pieces[0]) && loose->pieces[0].id == 0x0300000000000010 &&
                  loose->pieces[0].at == std::array{1.0, 2.0, 3.0},
              "with its id and its place in the world");
        Put(f.pieces[0], 0x40, std::array{1.0, std::nan(""), 3.0});
        Check(ReadLoosePieces(f.Player(), Fixture::kCargo)->count == 0, "a piece with no place is left out");
        Put(f.pad, 0x12D98, std::int32_t{100000});
        Check(!ReadLoosePieces(f.Player(), Fixture::kCargo), "an impossible count is no list");
        Put(f.pad, 0x12D98, std::int32_t{3});
        Put(f.pad, 0, std::uintptr_t{0x500});
        Check(!ReadLoosePieces(f.Player(), Fixture::kCargo), "another type in its place is no pad operator");
    }
    {
        Fixture f;
        const auto right = PlayersPickup(f.right.data(), f.Player());
        const auto left = PlayersPickup(f.left.data(), f.Player());
        Check(right && right->side == 1 && right->address == At(f.right) + Fixture::kPickup, "the right hand's pick-up part");
        Check(left && left->side == 0, "and the left one's");
        Check(!PlayersPickup(f.right.data(), f.Player() + 8) && !PlayersPickup(nullptr, f.Player()), "someone else's is not ours");

        Check(Idle(right->address), "a hand with nothing waiting is idle");
        for (const std::size_t field : {0x80, 0x128, 0x138}) {
            Put(f.right, Fixture::kPickup + field, std::uint64_t{7});
            Check(!Idle(right->address), "a hand with a target or a request waiting is not");
            Put(f.right, Fixture::kPickup + field, kNoPiece);
        }
        Put(f.right, Fixture::kPickup + 0x68, std::uint8_t{0x41});
        Check(!Idle(right->address), "nor a busy one");
        Put(f.right, Fixture::kPickup + 0x68, std::uint8_t{1});
        Put(f.right, Fixture::kPickup + 0x151, std::uint8_t{1});
        Check(!Idle(right->address), "nor one held up");
        Put(f.right, Fixture::kPickup + 0x151, std::uint8_t{0});

        Put(f.left, Fixture::kPickup + 0x78, std::uint64_t{0x11});
        Put(f.left, Fixture::kPickup + 0x138, std::uint64_t{0x12});
        Check(OtherHandWants(right->address, f.Player()) == std::array<std::uint64_t, 2>{0x11, 0x12}, "what the other hand is after");
        Put(f.left, Fixture::kPickup + 0x68, std::uint8_t{1});
        Check(OtherHandWants(right->address, f.Player()) == std::array{kNoPiece, kNoPiece}, "a part that is not the other hand says nothing");

        Ask(right->address, 0x10);
        Check(Get<std::uint64_t>(f.right, Fixture::kPickup + 0x138) == 0x10, "the request is written where the game takes it");
        Check(!Settle(right->address, 0x10), "a request the try left is not taken");
        Check(Get<std::uint64_t>(f.right, Fixture::kPickup + 0x138) == kNoPiece, "and is withdrawn, so nothing jumps in later");
        Ask(right->address, 0x10);
        Put(f.right, Fixture::kPickup + 0x138, kNoPiece);
        Put(f.right, Fixture::kPickup + 0x78, std::uint64_t{0x10});
        Check(Settle(right->address, 0x10), "a request the try moved to the piece being taken is taken");
        Put(f.right, Fixture::kPickup + 0x138, std::uint64_t{0x99});
        Put(f.right, Fixture::kPickup + 0x78, kNoPiece);
        Check(!Settle(right->address, 0x10) && Get<std::uint64_t>(f.right, Fixture::kPickup + 0x138) == 0x99,
              "the game's own request is left alone");
    }
    {
        Fixture f;
        Check(PlayersHolding(f.holding.data() + 0x6F0, f.Player()) == 1, "the right hand's holding part");
        Check(PlayersHolding(f.left_holding.data(), f.Player()) == 0, "the left one's");
        Check(!PlayersHolding(f.left_holding.data(), f.Player() + 8), "someone else's is not ours");
        Check(HeldPiece(f.holding.data() + 0x6F0) == 0x0300000000000020, "the piece it holds");
        Check(HeldPiece(f.left_holding.data()) == kNoPiece, "or none");

        Block entries(8), entry(0x118), list(8), entity(0x100);
        Put(f.slots, 0x10, std::int32_t{1});
        Put(f.slots, 0x18, At(entries));
        Put(entries, 0, At(entry));
        Put(entry, 0x108, std::int32_t{1});
        Put(entry, 0x110, At(list));
        Put(list, 0, At(f.pieces[0]));
        Put(f.pieces[0], 0xF8, At(entity) + 0x20);
        Put(entity, 0xE8, std::array{4.0, 5.0, 6.0});
        const auto expected_id = PieceId(At(f.pieces[0]));
        const auto where = [&] { return HeldPlace(f.Player(), 1, Fixture::kHands, expected_id); };
        Check(!where(), "an empty hand holds nothing anywhere");
        Put(f.slots, 0x20, std::uint16_t{4});
        Check(!where(), "a nonempty slot with a zero piece count cannot name a position");
        Put(f.slots, 0x24, std::uint16_t{1});
        Check(!where(), "a loose item has no confirmed position in the player's hand");
        Put(f.pieces[0], 0x98, At(f.slots));
        Check(where() == std::array{4.0, 5.0, 6.0}, "where the game placed the piece in the hand");
        Check(!HeldPlace(f.Player(), 1, Fixture::kHands, expected_id + 1), "a replacement cannot inherit the old position");
        Check(FirstPiece(At(f.slots)) == At(f.pieces[0]) && !FirstPiece(At(f.slots) + Fixture::kSlot), "the first piece of a slot");
        Block block(0x54);
        Put(block, 0, kNoPiece);
        Put(block, 0x44, std::uint32_t{0x100});
        Put(block, 0x48, 1.0f);
        Put(block, 0x50, 1.0f);
        Put(f.pieces[0], 0x18, std::uint64_t{123});
        ReleaseBlock changed{};
        const core::Vec3 speed{1, 2, 3};
        Check(WithThrow(At(f.slots), 123, block.data(), speed, changed), "an ordinary hand release accepts a throw");
        auto expected = block;
        Put(expected, 0x20, speed);
        Check(std::memcmp(changed.bytes.data(), expected.data(), expected.size()) == 0 && Get<float>(block, 0x20) == 0,
              "only the linear velocity of the local copy changes");
        Check(!WithThrow(At(f.slots), 321, block.data(), speed, changed) && !WithThrow(0, 123, block.data(), speed, changed) &&
                  !WithThrow(At(f.slots), 123, nullptr, speed, changed), "other pieces, empty slots and vehicle transfers are left alone");
        const core::Vec3 spin{0, -6, 0};
        Check(WithThrow(At(f.slots), 123, block.data(), speed, changed, spin), "a rotated throw matches the same normal release");
        Put(expected, 0x30, spin);
        Check(std::memcmp(changed.bytes.data(), expected.data(), expected.size()) == 0 && Get<float>(block, 0x34) == 0,
              "rotation writes only the angular field of the guarded copy");
        Check(WithThrow(At(f.slots), 123, block.data(), speed, changed, spin, 0x42), "and a throw of somebody");
        Put(expected, 0, std::uint64_t{0x42});
        Put(expected, 0x44, std::uint32_t{0x101});
        Check(std::memcmp(changed.bytes.data(), expected.data(), expected.size()) == 0 && Get<std::uint64_t>(block, 0) == kNoPiece,
              "says who threw it and that it strikes, and nothing else");
        Check(!WithThrow(At(f.slots), 123, block.data(), speed, changed, {0, -100, 0}), "reject an unbounded angular velocity");
        Check(WithThrow(At(f.slots), 123, block.data(), {0, 0, core::CargoFlight::kMostSpeed}, changed), "the fastest throw there is");
        Check(!WithThrow(At(f.slots), 123, block.data(), {0, 0, core::CargoFlight::kMostSpeed + 1}, changed), "and nothing faster");
        for (auto offset : {0x10, 0x20, 0x30, 0x44}) {
            auto other = block;
            Put(other, offset, 0.25f);
            Check(!WithThrow(At(f.slots), 123, other.data(), speed, changed), "the game's own motion or another release wins");
        }
        Put(entry, 0x108, std::int32_t{2});
        Put(f.pieces[0], 0x18, expected_id);
        Check(!where(), "more than one candidate does not identify a held piece");
        Check(!WithThrow(At(f.slots), 123, block.data(), speed, changed), "do not launch a stack");
        Put(entry, 0x108, std::int32_t{0});
        Check(!where(), "an entry without pieces says nothing");
    }
    {
        Block component(0x490), piece(0x100), native_type(0x50), entity(0xD0);
        Block group(0x68), entries(0x140), body(0x98), release(0x54);
        constexpr std::uint64_t id = (1ull << 56) + 7;
        Put(component, 0x48, At(entity));
        Put(component, 0x58, At(piece));
        Put(component, 0x128, std::int32_t{2});
        Put(component, 0x218, At(release));
        Put(component, 0x484, 1.5f);
        Put(piece, 0x18, id);
        Put(piece, 0x38, At(native_type));
        Put(piece, 0xF8, At(entity) + 0x20);
        Put(native_type, 0x49, std::uint8_t{8});
        Put(entity, 0xC8, At(group));
        Put(group, 0x58, std::int32_t{1});
        Put(group, 0x60, At(entries));
        Put(entries, 0xC0, At(body));
        Put(entries, 0x138, std::uint8_t{4});
        Put(body, 0x58, std::uintptr_t{1});
        Put(body, 0x7B, std::uint8_t{1});
        Put(release, 0x20, core::Vec3{2, .5f, .8f});
        Put(release, 0x30, core::Vec3{0, 0, -4});

        const auto read = [&] { return ReadCargoPhysics(component.data(), id); };
        const auto before = read();
        Check(before && before->queued == true && before->linear && before->linear->x == 2 &&
                  before->kind == 8 && before->native_gate == 2 && before->zero_velocity_seconds == 1.5f &&
                  before->body == true && before->body_rejects_velocity == true,
              "read the queued vector and the native reasons the exact free body may not apply it");
        Check(before && before->angular && before->angular->z == -4, "read the independent queued angular vector");
        Check(!ReadCargoPhysics(component.data(), id + 1), "no readings from a competing piece");
        const core::Vec3 linear{2, .5f, .8f}, spin{0, 0, -5};
        const auto turn = [&] { return SupplyCargoSpin(component.data(), id, linear, spin); };
        const auto fall = [&] { return EndCargoHold(component.data(), id); };
        const auto held = [&] { return Get<float>(component, 0x484); };
        Check(!fall() && held() == 1.5f, "a piece the game has not freed yet keeps its hold");
        Check(!turn(), "native gate or rejecting body cannot take a queued turn");
        Put(component, 0x128, std::int32_t{0});
        Check(!EndCargoHold(component.data(), id + 1) && !EndCargoHold(component.data(), kNoPiece) &&
                  !EndCargoHold(nullptr, id) && held() == 1.5f, "and so does any other piece");
        for (int kind = 0; kind < 32; ++kind) {
            Put(native_type, 0x49, static_cast<std::uint8_t>(kind));
            Put(component, 0x484, 2.0f);
            Check(fall() == (kind == 8) && held() == (kind == 8 ? 0 : 2), "only a folded carrier has a hold to end");
        }
        Put(native_type, 0x49, std::uint8_t{8});
        Put(component, 0x484, 0.0f);
        Check(!fall(), "a carrier not held yet is asked again");
        for (const float other : {-.01f, 2.01f, 1e9f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
            Put(component, 0x484, other);
            Check(!fall() && Get<std::uint32_t>(component, 0x484) == std::bit_cast<std::uint32_t>(other),
                  "a number that is not the game's hold is left alone");
        }
        Put(component, 0x484, 2.0f);
        Put(piece, 0x38, std::uintptr_t{0});
        Check(!fall() && held() == 2, "nor is one of a piece without a type");
        Put(piece, 0x38, At(native_type));
        Put(piece, 0x98, At(group));
        Check(!fall() && held() == 2, "nor of one that is carried again");
        Put(piece, 0x98, std::uintptr_t{0});
        Put(component, 0x484, 0.0f);
        Put(body, 0x7B, std::uint8_t{0});
        Check(!turn() && read()->angular->z == -4, "the native angular vector wins");
        Put(release, 0x30, core::Vec3{});
        Check(!SupplyCargoSpin(component.data(), id + 1, linear, spin) &&
              !SupplyCargoSpin(component.data(), id, {2, .6f, .8f}, spin) &&
              !SupplyCargoSpin(component.data(), id, linear, {0, 0, 90}), "only the exact accepted throw can spin");
        Put(release, 0x10, core::Vec3{1, 0, 0});
        Check(!turn(), "native impulse takes priority");
        Put(release, 0x10, core::Vec3{});
        Check(turn() && read()->angular->z == -5 && read()->linear->x == 2 && !turn(),
              "one signed turn reaches only the empty angular field of the exact queued release");
        Put(release, 0x30, core::Vec3{});
        Put(release, 0x20, core::Vec3{});
        Check(!SupplyCargoSpin(component.data(), id, {}, spin), "a stationary put-down cannot spin");
        for (const float speed : {8.2f, core::CargoFlight::kMostSpeed, core::CargoFlight::kMostSpeed + 1}) {
            Put(release, 0x30, core::Vec3{});
            Put(release, 0x20, core::Vec3{speed, 0, 0});
            Check(SupplyCargoSpin(component.data(), id, {speed, 0, 0}, spin) == (speed <= core::CargoFlight::kMostSpeed),
                  "a piece thrown as fast as his arm turns too, and nothing faster");
        }
        Put(release, 0x20, linear);
        Put(piece, 0x98, At(group));
        Check(!read() && !turn(), "a carried piece cannot be read or spun as a free one");
        Put(piece, 0x98, std::uintptr_t{0});
        Put(piece, 0xF8, At(body) + 0x20);
        Check(!read(), "a reused component for another entity cannot supply the body's status");
        Put(piece, 0xF8, At(entity) + 0x20);
        Put(component, 0x218, std::uintptr_t{0});
        Put(entries, 0x138, std::uint8_t{0});
        const auto after = read();
        Check(after && after->queued == false && !after->linear && !after->angular &&
                  after->body == false && !after->body_rejects_velocity,
              "a known empty release or body list cannot be reported as an applied zero velocity");
    }
    {
        // The put-down waits for its animation. Only the same piece, already going down to the world, may skip that wait.
        Block hand = Block(0x140);
        const std::uint64_t id = 0x0300000000000020;
        Put(hand, 0xD0, id);
        const auto waited = [&] { return Get<float>(hand, 0x20); };
        Check(!HastenPutDown(hand.data(), id) && waited() == 0, "a held piece that is not going down stays in the hand");
        Put(hand, 0, std::uint8_t{1});
        Put(hand, 0x20, .016f);
        Check(!HastenPutDown(hand.data(), id + 1) && !HastenPutDown(hand.data(), kNoPiece) && waited() == .016f,
              "another piece cannot be let go");
        Put(hand, 0x130, std::uintptr_t{0x1000});
        Check(!HastenPutDown(hand.data(), id) && waited() == .016f, "a transfer to a vehicle keeps the game's own timing");
        Put(hand, 0x130, std::uintptr_t{0});
        for (const auto flags : {std::uint8_t{3}, std::uint8_t{5}}) {
            Put(hand, 0, flags);
            Check(!HastenPutDown(hand.data(), id) && waited() == .016f, "so does a longer put-down or one with a camera");
        }
        Put(hand, 0, std::uint8_t{1});
        Check(HastenPutDown(hand.data(), id) && waited() > 5, "a piece going down to the world leaves on the next update");
        Check(!HastenPutDown(hand.data(), id), "and is asked for once");
    }
    {
        Block piece = Block(0x100), entity = Block(0x190);
        const std::uint64_t id = 0x0300000000000021;
        Put(piece, 0x18, id);
        Put(piece, 0xF8, At(entity) + 0x20);
        Put(entity, 0xE8, std::array{10.0, 20.0, 30.0});
        Put(entity, 0x100, std::array{core::Vec3{0, 1, 0}, core::Vec3{-1, 0, 0}, core::Vec3{0, 0, 1}});
        Check(!ReadPieceBox(At(piece), id), "a box the game has not measured is no box");
        Put(entity, 0x170, std::array{-.3f, -.2f, 0.f, 0.f, .3f, .2f, .4f, 0.f});
        const auto box = ReadPieceBox(At(piece), id);
        Check(box && box->world.position[1] == 20 && box->low.x == -.3f && box->high.z == .4f, "a piece's own box and its place");
        Check(!ReadPieceBox(At(piece), id + 1), "another piece's box is not this one's");
        Put(entity, 0x180, std::array{-.4f, .2f, .4f, 0.f});
        Check(!ReadPieceBox(At(piece), id), "a box inside out is no box");
    }
    Check(!ResolveCargoTables(), "only the game has these types");
    return 0;
}
