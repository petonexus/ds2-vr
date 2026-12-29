#include "decima/hand_cargo.h"

#include "core/throw_motion.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

#include "decima/display_size.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

// The player's pad operator lists the pieces around the player every frame, for the buttons.
constexpr std::size_t kPadOperator = 0x56E0, kListed = 0xD98, kListedCount = 0x12D98;
constexpr std::int32_t kMostListed = (kListedCount - kListed) / sizeof(Address);

// A piece of cargo, DSBaggageInfo.
struct Piece {
    std::byte before[0x18];
    std::uint64_t id;
    std::byte between[0x40 - 0x20];
    double at[3];
    std::byte more[0x83 - 0x58];
    std::uint8_t state;  // 0 and 3 are states the game's hands never take
    std::byte rest[0x98 - 0x84];
    Address slot;  // the slot it is in, or zero
};
static_assert(offsetof(Piece, id) == 0x18 && offsetof(Piece, at) == 0x40 && offsetof(Piece, state) == 0x83 &&
              offsetof(Piece, slot) == 0x98);

// What a slot holds: entries of pieces, each with a count and an array of them. A piece's entity is its handle less 0x20,
// and keeps its place in the world at +0xE8.
constexpr std::size_t kEntries = 0x10, kEntryList = 0x18, kPiecesCount = 0x108, kPieces = 0x110, kHandle = 0xF8, kPlace = 0xE8;

// The pick-up part of a hand.
constexpr std::size_t kPlayerOfPickup = 0x18, kOtherPickup = 0x60, kPickupFlags = 0x68, kTaking = 0x78, kTarget = 0x80;
constexpr std::size_t kOtherRequest = 0x128, kRequest = 0x138, kHeldUp = 0x151;
constexpr std::uint8_t kRight = 1, kBusy = 0x40;  // of the flags
constexpr std::size_t kPickupOfPlugin = 0x150;

// The holding part of a hand.
constexpr std::size_t kPlayerOfHolding = 0x28, kHoldingFlags = 0x70, kHeld = 0xD0;
constexpr std::size_t kPending = 0xCC, kDestination = 0x138;
constexpr std::uint8_t kStow = 2, kPutDown = 4;
// Its first byte says that a piece is going down (1), with the longer limit (2) or a vehicle's camera (4). 0x10D9360 compares
// the seconds since the start with 2 or 5.
constexpr std::size_t kGoingDownFor = 0x20, kIntoVehicle = 0x130;
constexpr std::uint8_t kGoingDown = 1, kGoingDownBits = 7;
constexpr float kPastPutDown = 10;

// Of an entity: two corners of its own box, four floats each.
constexpr std::size_t kLocalBox = 0x170;

Address Part(Address player, std::size_t offset, Address table) noexcept {
    Address part = 0, actual = 0;
    return ReadMemory(player + offset, part) && ReadMemory(part, actual) && actual == table ? part : 0;
}

template <typename T>
T Field(Address address, T otherwise) noexcept {
    T value{};
    return ReadMemory(address, value) ? value : otherwise;
}

// A part of one of the player's hands: it names the player, and its flags name the hand.
bool IsHand(Address part, std::size_t player_at, std::size_t flags_at, Address player, int side) noexcept {
    std::uint8_t flags = 0;
    return part && player && Field<Address>(part + player_at, 0) == player && ReadMemory(part + flags_at, flags) &&
           (flags & kRight) == (side == 1 ? kRight : 0);
}

}  // namespace

std::optional<CargoTables> ResolveCargoTables() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const CargoTables tables{base + 0x324B550};
    if (!IsPrimaryTable(tables.pad_operator, base + 0x43541B0, 0xB6C40)) return {};
    return tables;
}

std::optional<CargoLookup> ResolveCargoLookup(const void* load, FindCargoPiece* find) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto global = reinterpret_cast<Address>(GlobalOf(load));
    const auto table = base + 0x327CA78;
    if (!base || !find || global != base + 0x623EA48 || !IsPrimaryTable(table, base + 0x436CC00, 0x36CE0)) return {};
    return CargoLookup{global, table, find};
}

std::optional<CargoPieceFrame> ReadCargoPiece(const CargoLookup& lookup, std::uint64_t id, Address hand_slot) noexcept {
    const auto manager = Field<Address>(lookup.global, 0);
    if (id == kNoPiece || !lookup.find || !manager || Field<Address>(manager, 0) != lookup.table) return {};
    const auto piece = lookup.find(manager, &id);
    if (piece > UINTPTR_MAX - kHandle || PieceId(piece) != id) return {};

    Address handle = 0, slot = 0;
    if (!ReadMemory(piece + offsetof(Piece, slot), slot) ||
        (slot && (slot != hand_slot || FirstPiece(hand_slot) != piece)) ||
        !ReadMemory(piece + kHandle, handle) || handle < 0x20) return {};
    const auto frame = ReadEntityFrame(reinterpret_cast<const void*>(handle - 0x20));
    Address verified_slot = ~Address{0};
    if (!frame || !ReadMemory(piece + offsetof(Piece, slot), verified_slot) || verified_slot != slot ||
        (slot && FirstPiece(hand_slot) != piece) || Field<Address>(piece + kHandle, 0) != handle || PieceId(piece) != id ||
        Field<Address>(lookup.global, 0) != manager) return {};
    return CargoPieceFrame{slot != 0, *frame};
}

std::optional<LoosePieces> ReadLoosePieces(std::uintptr_t player, const CargoTables& tables) noexcept {
    const auto pad = Part(player, kPadOperator, tables.pad_operator);
    std::int32_t count = 0;
    if (!pad || !ReadMemory(pad + kListedCount, count) || count < 0 || count > kMostListed) return {};
    LoosePieces loose;
    std::array<Address, 64> batch{};
    for (std::int32_t first = 0; first < count && loose.count < kMostLoose; first += static_cast<std::int32_t>(batch.size())) {
        const auto size = std::min<std::size_t>(batch.size(), static_cast<std::size_t>(count - first));
        if (!ReadMemory(pad + kListed + static_cast<Address>(first) * sizeof(Address), batch.data(), size * sizeof(Address))) return {};
        for (std::size_t i = 0; i < size && loose.count < kMostLoose; ++i) {
            Piece piece{};
            if (!ReadMemory(batch[i], piece) || piece.state == 0 || piece.state == 3 || piece.slot || piece.id == kNoPiece ||
                !std::isfinite(piece.at[0]) || !std::isfinite(piece.at[1]) || !std::isfinite(piece.at[2])) continue;
            loose.pieces[loose.count++] = {batch[i], piece.id, {piece.at[0], piece.at[1], piece.at[2]}};
        }
    }
    return loose;
}

std::optional<PieceBox> ReadPieceBox(std::uintptr_t piece, std::uint64_t id) noexcept {
    Address handle = 0;
    std::array<float, 8> box{};
    if (id == kNoPiece || PieceId(piece) != id || !ReadMemory(piece + kHandle, handle) || handle < 0x20 ||
        !ReadMemory(handle - 0x20 + kLocalBox, box)) return {};
    const auto world = ReadEntityFrame(reinterpret_cast<const void*>(handle - 0x20));
    // A box that the game has not measured yet is empty or inside out.
    for (std::size_t i = 0; i < 3; ++i) if (!(box[4 + i] - box[i] >= .03f && box[4 + i] - box[i] <= 3 && std::abs(box[i]) <= 3)) return {};
    if (!world || Field<Address>(piece + kHandle, 0) != handle || PieceId(piece) != id) return {};
    return PieceBox{*world, {box[0], box[1], box[2]}, {box[4], box[5], box[6]}};
}

std::optional<LooseState> ReadLooseState(std::uintptr_t piece, std::uint64_t id) noexcept {
    constexpr std::size_t kFlagWords = 0xE8;
    Piece read{};
    std::array<std::uint32_t, 2> words{};
    if (id == kNoPiece || !piece || !ReadMemory(piece, read) || read.id != id || !ReadMemory(piece + kFlagWords, words) ||
        PieceId(piece) != id) return {};
    return LooseState{read.state, words[0], words[1], read.slot != 0};
}

std::optional<PickupPart> PlayersPickup(const void* plugin, std::uintptr_t player) noexcept {
    const auto part = reinterpret_cast<Address>(plugin) + kPickupOfPlugin;
    if (!plugin || !player || Field<Address>(part + kPlayerOfPickup, 0) != player) return {};
    std::uint8_t flags = 0;
    if (!ReadMemory(part + kPickupFlags, flags)) return {};
    return PickupPart{part, (flags & kRight) ? 1 : 0};
}

bool Idle(std::uintptr_t pickup) noexcept {
    return Field<std::uint64_t>(pickup + kRequest, 0) == kNoPiece && Field<std::uint64_t>(pickup + kOtherRequest, 0) == kNoPiece &&
           Field<std::uint64_t>(pickup + kTarget, 0) == kNoPiece && !(Field<std::uint8_t>(pickup + kPickupFlags, kBusy) & kBusy) &&
           Field<std::uint8_t>(pickup + kHeldUp, 1) == 0;
}

std::array<std::uint64_t, 2> OtherHandWants(std::uintptr_t pickup, std::uintptr_t player) noexcept {
    const auto other = Field<Address>(pickup + kOtherPickup, 0);
    const int side = (Field<std::uint8_t>(pickup + kPickupFlags, 0) & kRight) ? 1 : 0;
    if (!IsHand(other, kPlayerOfPickup, kPickupFlags, player, 1 - side)) return {kNoPiece, kNoPiece};
    return {Field<std::uint64_t>(other + kTaking, kNoPiece), Field<std::uint64_t>(other + kRequest, kNoPiece)};
}

void Ask(std::uintptr_t pickup, std::uint64_t id) noexcept {
    *reinterpret_cast<volatile std::uint64_t*>(pickup + kRequest) = id;
}

bool Settle(std::uintptr_t pickup, std::uint64_t id) noexcept {
    auto* request = reinterpret_cast<volatile std::uint64_t*>(pickup + kRequest);
    if (*request == id) *request = kNoPiece;
    return Field<std::uint64_t>(pickup + kTaking, kNoPiece) == id;
}

std::uint64_t PieceId(std::uintptr_t piece) noexcept {
    return piece ? Field<std::uint64_t>(piece + offsetof(Piece, id), kNoPiece) : kNoPiece;
}

std::uintptr_t FirstPiece(std::uintptr_t slot) noexcept {
    Address entries = 0, entry = 0, pieces = 0, piece = 0;
    std::int32_t entry_count = 0, piece_count = 0;
    return slot && Field<std::uint16_t>(slot + 0x20, 0) != 0 && ReadMemory(slot + kEntries, entry_count) && entry_count > 0 &&
                   ReadMemory(slot + kEntryList, entries) && ReadMemory(entries, entry) && ReadMemory(entry + kPiecesCount, piece_count) &&
                   piece_count > 0 && ReadMemory(entry + kPieces, pieces) && ReadMemory(pieces, piece)
               ? piece : 0;
}

namespace {
// Every piece in this slot, until `see` has had enough and says false. That is then the answer.
template <typename See>
bool EachIn(Address slot, See&& see) noexcept {
    const auto entries = slot ? Field<std::int32_t>(slot + kEntries, 0) : 0;
    const auto list = slot ? Field<Address>(slot + kEntryList, 0) : 0;
    for (std::int32_t i = 0; list && i < entries; ++i) {
        const auto entry = Field<Address>(list + i * sizeof(Address), 0);
        const auto size = entry ? Field<std::int32_t>(entry + kPiecesCount, 0) : 0;
        const auto pieces = entry ? Field<Address>(entry + kPieces, 0) : 0;
        for (std::int32_t j = 0; pieces && j < size; ++j) {
            const auto piece = Field<Address>(pieces + j * sizeof(Address), 0);
            if (!piece) break;  // a list that cannot be read has no end either
            if (!see(piece)) return false;
        }
        if (!entry) break;
    }
    return true;
}

// Every piece in the player's slots of these kinds, in the same way.
template <std::size_t N, typename See>
void EachPiece(Address player, const HandTables& tables, const std::array<std::uint8_t, N>& kinds, See&& see) noexcept {
    for (const auto kind : kinds) {
        const auto slot = PlayerSlot(player, kind, tables);
        if (!EachIn(slot, [&](Address piece) { return see(piece, slot, kind); })) return;
    }
}
}  // namespace

namespace {
template <std::size_t N>
std::size_t EntitiesIn(Address player, const HandTables& tables, const std::array<std::uint8_t, N>& kinds, std::span<const void*> found) noexcept {
    std::size_t count = 0;
    if (found.empty()) return 0;
    EachPiece(player, tables, kinds, [&](Address piece, Address, std::uint8_t) {
        if (const auto handle = Field<Address>(piece + kHandle, 0); handle > 0x20) found[count++] = reinterpret_cast<const void*>(handle - 0x20);
        return count < found.size();
    });
    return count;
}
}  // namespace

std::size_t PiecesAtHand(std::uintptr_t player, const HandTables& tables, std::span<const void*> found) noexcept {
    return EntitiesIn(player, tables, std::array{HandSlotKind(0), HandSlotKind(1), kRightArmSlot, kLeftArmSlot, kRightWaistSlot, kLeftWaistSlot}, found);
}

std::size_t PiecesOnBack(std::uintptr_t player, const HandTables& tables, std::span<const void*> found) noexcept {
    return EntitiesIn(player, tables, std::array{kBackSlot}, found);
}

std::size_t PiecesOnArm(std::uintptr_t player, int side, const HandTables& tables, std::span<const void*> found) noexcept {
    return EntitiesIn(player, tables, std::array{side == 0 ? kLeftArmSlot : kRightArmSlot}, found);
}

std::size_t PiecesAtWaist(std::uintptr_t player, const HandTables& tables, std::span<const void*> found) noexcept {
    return EntitiesIn(player, tables, std::array{kRightWaistSlot, kLeftWaistSlot}, found);
}

WornPieces ReadWornPieces(std::uintptr_t player, const HandTables& tables) noexcept {
    WornPieces worn;
    EachPiece(player, tables, std::array{kRightArmSlot, kLeftArmSlot, kRightWaistSlot, kLeftWaistSlot},
              [&](Address piece, Address slot, std::uint8_t kind) {
                  const auto id = PieceId(piece);
                  if (id != kNoPiece && Field<Address>(piece + offsetof(Piece, slot), 0) == slot) worn.pieces[worn.count++] = {piece, id, kind};
                  return worn.count < worn.pieces.size();
              });
    return worn;
}

std::size_t PiecesCarried(std::uintptr_t player, const HandTables& tables, std::span<WornPiece> found) noexcept {
    std::size_t count = 0;
    if (found.empty()) return 0;
    EachPiece(player, tables, std::array{kBackSlot, kRightArmSlot, kLeftArmSlot, kRightWaistSlot, kLeftWaistSlot},
              [&](Address piece, Address slot, std::uint8_t kind) {
                  const auto id = PieceId(piece);
                  if (id != kNoPiece && Field<Address>(piece + offsetof(Piece, slot), 0) == slot) found[count++] = {piece, id, kind};
                  return count < found.size();
              });
    return count;
}

std::size_t PiecesInSlot(std::uintptr_t slot, std::uint8_t kind, std::span<WornPiece> found) noexcept {
    std::size_t count = 0;
    if (found.empty()) return 0;
    EachIn(slot, [&](Address piece) {
        const auto id = PieceId(piece);
        if (id != kNoPiece && Field<Address>(piece + offsetof(Piece, slot), 0) == slot) found[count++] = {piece, id, kind};
        return count < found.size();
    });
    return count;
}

bool SlotPieces::Has(std::uint64_t id) const noexcept {
    if (count > ids.size()) return false;
    return std::find(ids.begin(), ids.begin() + count, id) != ids.begin() + count;
}

bool CargoInventory::Unique() const noexcept {
    if (left.count > left.ids.size() || right.count > right.ids.size() || back.count > back.ids.size()) return false;
    for (unsigned i = 0; i < left.count; ++i) if (right.Has(left.ids[i]) || back.Has(left.ids[i])) return false;
    for (unsigned i = 0; i < right.count; ++i) if (back.Has(right.ids[i])) return false;
    return true;
}

std::optional<std::uint16_t> SlotPieceCount(Address slot) noexcept {
    constexpr unsigned kTotal = 0x24;
    std::uint16_t total{};
    if (slot && slot <= UINTPTR_MAX - kTotal && ReadMemory(slot + kTotal, total)) return total;
    return {};
}

namespace {
std::optional<SlotPieces> ReadPieces(Address slot, std::span<WornPiece> read = {}, std::uint8_t kind = 0) noexcept {
    if (!slot || slot > UINTPTR_MAX - 0x24) return {};
    const auto units = SlotUnits(slot), total = SlotPieceCount(slot);
    SlotPieces found;
    std::int32_t entries{};
    Address list{};
    if (!units || !total || *total > found.ids.size() || (!read.empty() && *total > read.size()) ||
        !ReadMemory(slot + kEntries, entries) || entries < 0 ||
        entries > 256 || !ReadMemory(slot + kEntryList, list) || (entries && !list)) return {};
    found.units = *units;
    const auto item = [](Address data, std::size_t i, Address& at) {
        return data && i <= (UINTPTR_MAX - data) / sizeof(Address) && ReadMemory(data + i * sizeof(Address), at) && at;
    };
    for (int i = 0; i < entries; ++i) {
        Address entry{}, pieces{};
        std::int32_t size{};
        if (!item(list, i, entry) || entry > UINTPTR_MAX - kPieces || !ReadMemory(entry + kPiecesCount, size) ||
            size < 0 || size > *total - found.count || !ReadMemory(entry + kPieces, pieces)) return {};
        for (int j = 0; j < size; ++j) {
            Address at{};
            Piece piece{};
            if (!item(pieces, j, at) || !ReadMemory(at, piece) || piece.slot != slot || piece.id == kNoPiece ||
                found.Has(piece.id)) return {};
            if (!read.empty()) read[found.count] = {at, piece.id, kind};
            found.ids[found.count++] = piece.id;
        }
    }
    if (found.count != *total || SlotUnits(slot) != units || SlotPieceCount(slot) != total) return {};
    return found;
}
}  // namespace

std::optional<SlotPieces> ReadSlotPieces(Address slot) noexcept { return ReadPieces(slot); }

CarriedPiecesRead ReadCarriedPieces(Address player, const HandTables& tables, std::span<WornPiece> found) noexcept {
    constexpr std::array kinds{kBackSlot, kRightArmSlot, kLeftArmSlot, kRightWaistSlot, kLeftWaistSlot};
    std::array<Address, kinds.size()> slots{}, again{};
    std::array<std::uint16_t, kinds.size()> counts{};
    if (!PlayerSlots(player, tables, kinds, slots) || !slots[0]) return {};
    std::size_t total = 0, offset = 0;
    for (std::size_t i = 0; i < slots.size(); ++i) {
        if (!slots[i]) continue;
        const auto count = SlotPieceCount(slots[i]);
        if (!count) return {};
        counts[i] = *count;
        total += *count;
    }
    if (total > found.size()) return {total, false};
    for (std::size_t i = 0; i < slots.size(); ++i) {
        if (!slots[i]) continue;
        const auto read = ReadPieces(slots[i], found.subspan(offset, counts[i]), kinds[i]);
        if (!read || read->count != counts[i] ||
            std::ranges::any_of(found.first(offset), [&](const WornPiece& prior) { return read->Has(prior.id); })) return {total, false};
        offset += counts[i];
    }
    if (!PlayerSlots(player, tables, kinds, again) || again != slots) return {total, false};
    for (std::size_t i = 0; i < slots.size(); ++i)
        if (slots[i] && SlotPieceCount(slots[i]) != counts[i]) return {total, false};
    return {total, true};
}

std::optional<CargoInventory> ReadCargoInventory(Address player, const HandTables& tables) noexcept {
    const auto back = ReadSlotPieces(PlayerSlot(player, kBackSlot, tables));
    const auto left = ReadSlotPieces(HandSlot(player, 0, tables)), right = ReadSlotPieces(HandSlot(player, 1, tables));
    if (!back || !left || !right) return {};
    const CargoInventory inventory{*back, *left, *right};
    if (!inventory.Unique()) return {};
    return inventory;
}

std::optional<std::array<double, 3>> HeldPlace(std::uintptr_t player, int side, const HandTables& tables,
                                              std::uint64_t id) noexcept {
    if (!player || (side != 0 && side != 1) || id == kNoPiece) return {};
    const auto slot = HandSlot(player, side, tables);
    const auto held = ReadSlotPieces(slot);
    if (!held || held->count != 1 || held->ids[0] != id) return {};
    const auto piece = FirstPiece(slot);
    Address handle = 0;
    std::array<double, 3> place{};
    if (!piece || !ReadMemory(piece + kHandle, handle) || handle < 0x20 || !ReadMemory(handle - 0x20 + kPlace, place) ||
        !std::isfinite(place[0]) || !std::isfinite(place[1]) || !std::isfinite(place[2]) ||
        PieceId(piece) != id || Field<Address>(piece + offsetof(Piece, slot), 0) != slot ||
        HandSlot(player, side, tables) != slot || FirstPiece(slot) != piece || SlotPieceCount(slot) != 1) return {};
    return place;
}

std::optional<int> PlayersHolding(const void* holding, std::uintptr_t player) noexcept {
    const auto part = reinterpret_cast<Address>(holding);
    for (const int side : {0, 1}) {
        if (IsHand(part, kPlayerOfHolding, kHoldingFlags, player, side)) return side;
    }
    return {};
}

std::uint64_t HeldPiece(const void* holding) noexcept {
    return Field<std::uint64_t>(reinterpret_cast<Address>(holding) + kHeld, kNoPiece);
}

bool HastenPutDown(void* holding, std::uint64_t id) noexcept {
    const auto at = reinterpret_cast<Address>(holding);
    float seconds = 0;
    if (!at || id == kNoPiece || HeldPiece(holding) != id || (Field<std::uint8_t>(at, 0) & kGoingDownBits) != kGoingDown ||
        Field<Address>(at + kIntoVehicle, 1) != 0 || !ReadMemory(at + kGoingDownFor, seconds) ||
        !(seconds >= 0 && seconds < kPastPutDown)) return false;
    *reinterpret_cast<volatile float*>(at + kGoingDownFor) = kPastPutDown;
    return true;
}

bool LetGoNow(ReleaseHeld* release, void* holding, Address player, int side, std::uint64_t id, const HandTables& tables) noexcept {
    const auto at = reinterpret_cast<Address>(holding);
    if (!release || !at || id == kNoPiece || HeldPiece(holding) != id || Field<std::uint8_t>(at, 0xFF) & kGoingDownBits ||
        (Field<std::uint8_t>(at + kPending, 0) & (kStow | kPutDown)) != kPutDown || Field<Address>(at + kIntoVehicle, 1) != 0) return false;
    // The tests of 0x10D91A0 before it begins a put-down, and that the hand is in its holding state.
    const auto state = ReadHandState(player, tables);
    if (!state || !CargoStrikeReady(*state, static_cast<std::size_t>(side)) || Cuffed(*state)) return false;
    release(holding);
    return true;
}

bool CanStowHeld(const void* holding, Address player, int side, std::uint64_t id,
                 const HandTables& tables, PieceFits* fits) noexcept {
    const auto at = reinterpret_cast<Address>(holding);
    if (!at || !player || !fits || id == kNoPiece || PlayersHolding(holding, player) != side ||
        HeldPiece(holding) != id || (Field<std::uint8_t>(at + kPending, 0xFF) & (kStow | kPutDown))) return false;
    const auto state = ReadHandState(player, tables);
    if (!state || !CanStowOnBack(*state, side)) return false;
    const auto hand = HandSlot(player, side, tables), pack = PlayerSlot(player, kBackSlot, tables);
    const auto piece = FirstPiece(hand);
    if (!piece || !pack || SlotPieceCount(hand) != 1 || PieceId(piece) != id ||
        Field<Address>(piece + offsetof(Piece, slot), 0) != hand) return false;
    return fits(piece, pack) == 0;
}

bool QueueBackpack(void* holding, std::uint64_t id, StowRequest* request) noexcept {
    const auto at = reinterpret_cast<Address>(holding);
    const auto pending = [at] { return Field<std::uint8_t>(at + kPending, 0xFF) & (kStow | kPutDown); };
    if (!at || !request || id == kNoPiece || pending() || HeldPiece(holding) != id) return false;
    // The native return code alone also covers a busy or rejected request.
    return request(holding, kBackSlot) && pending() == kStow && HeldPiece(holding) == id &&
           Field<std::uint8_t>(at + kDestination, 0) == kBackSlot;
}

std::optional<std::uint64_t> PlayerHandle(Address player) noexcept {
    std::uint64_t handle = kNoPiece;
    return player && ReadMemory(player + 0x320, handle) && handle != kNoPiece ? std::optional(handle) : std::nullopt;
}

bool HasThrownBlow(const void* instruction) noexcept {
    constexpr std::uint16_t kThrown = 0x292;  // BaggageThrow
    constexpr std::int32_t kMost = 0x4000;
    const auto at = reinterpret_cast<Address>(instruction);
    std::int32_t way = 0, count = 0;
    Address list = 0, blows = 0;
    if (!at || !ReadMemory(at + 3, way) || !ReadMemory(at + 7 + way, list) || !list || !ReadMemory(list + 0x20, count) ||
        count <= 0 || count > kMost || !ReadMemory(list + 0x28, blows) || !blows) return false;
    for (std::int32_t i = 0; i < count; ++i) {
        Address blow = 0;
        std::uint16_t kind = 0;
        if (!ReadMemory(blows + sizeof(Address) * i, blow) || !blow || !ReadMemory(blow + 0x20, kind)) return false;
        if (kind == kThrown) return true;
    }
    return false;
}

bool WithThrow(Address slot, std::uint64_t id, const void* block, core::Vec3 velocity, ReleaseBlock& copy, core::Vec3 spin,
               std::optional<std::uint64_t> thrower) noexcept {
    if (!slot || id == kNoPiece || !block || !(core::Length(velocity) <= core::CargoFlight::kMostSpeed + .01f) ||
        !(core::Length(spin) <= core::Swing::kMaxSpin)) return false;
    const auto list = Field<Address>(slot + kEntryList, 0);
    const auto entry = list ? Field<Address>(list, 0) : 0;
    if (!entry || Field<int>(slot + kEntries, 0) != 1 || Field<int>(entry + kPiecesCount, 0) != 1) return false;
    const auto piece = FirstPiece(slot);
    if (!piece || PieceId(piece) != id ||
        !ReadMemory(reinterpret_cast<Address>(block), copy.bytes)) return false;
    // The world path at 0x10DCC36 sets these flags and zeros the impulse, velocity and spin.
    const auto read = [&]<typename T>(std::size_t at, T value) {
        std::memcpy(&value, copy.bytes.data() + at, sizeof value);
        return value;
    };
    if (read(0, std::uint64_t{}) != kNoPiece || read(0x44, 0u) != 0x100 || read(0x40, 0u) ||
        read(0x48, 0.0f) != 1.0f || read(0x50, 0.0f) != 1.0f) return false;
    for (std::size_t offset = 0x10; offset < 0x40; offset += 4) if (read(offset, 0u)) return false;
    static_assert(sizeof(velocity) == 12);
    std::memcpy(copy.bytes.data() + 0x20, &velocity, sizeof velocity);
    std::memcpy(copy.bytes.data() + 0x30, &spin, sizeof spin);
    if (thrower) {
        std::memcpy(copy.bytes.data(), &*thrower, sizeof *thrower);
        copy.bytes[0x44] = std::byte{1};
    }
    return true;
}

}  // namespace decima
