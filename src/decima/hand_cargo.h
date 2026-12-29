// Cargo taken into a hand and let go, through the requests of the game's own hands. Only in the build whose types these are.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "core/pose.h"
#include "decima/arm_pose.h"
#include "decima/hand_state.h"
#include "decima/signatures.h"

namespace decima {

// Virtual slot 1 of the pick-up plugin of each hand: the game asks whether the hand starts a pick-up. On the game's thread.
using HandPickupTry = bool(void* plugin);
inline constexpr Signature kRightPickupTry{
    "Hand pick-up plugin, right, virtual slot 1",
    "40 53 48 81 EC 90 00 00 00 48 8B D9 E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? C5 FA 10 05 ?? ?? ?? ?? C5 F0 57 C9"};
inline constexpr Signature kLeftPickupTry{
    "Hand pick-up plugin, left, virtual slot 1",
    "40 53 48 81 EC 90 00 00 00 48 8B D9 E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? 48 8B 43 50"};
// Whether the pick-up part of a hand may take a piece now; the second argument is 1 for a piece the hand keeps.
using HandFree = bool(std::uintptr_t pickup, bool keep);
inline constexpr Signature kHandFree{"Hand free for a pick-up", "C5 FA 10 81 94 00 00 00 C5 F0 57 C9 C5 F8 2F C1 4C 8B C1 0F 87"};
// Once a frame for the holding part of each hand, on the game's thread, with the frame's seconds.
using HoldingUpdate = void(void* holding, float seconds);
inline constexpr Signature kHoldingUpdate{
    "Holding part of a hand, update",
    "40 53 48 81 EC B0 00 00 00 F6 41 25 01 48 8B D9 C5 F8 29 BC 24 90 00 00 00 C5 F8 28 F9"};
// The two actions have distinct native requests. Avoid the automatic stow-or-drop helper.
using PutDownRequest = bool(void* holding, const std::uint64_t* id);
inline constexpr Signature kPutDownRequest{"Request: put down", "48 89 5C 24 10 57 48 83 EC 20 48 8B 41 28 48 8B FA 0F B6 51 70"};
using StowRequest = bool(void* holding, std::uint8_t target);
inline constexpr Signature kStowRequest{
    "Request: stow in a specific slot", "48 89 5C 24 10 57 48 83 EC 20 48 8B 41 28 0F B6 FA 0F B6 51 70 48 8B D9 F6 D2 80"};
// Moves a piece into the player's slot of a kind, with the game's own locks and no animation; the last argument is 1. Its
// answer says little: read the slot afterwards. RCX is the carrier component.
using MoveToSlot = std::uint8_t(std::uintptr_t carrier, std::uintptr_t piece, std::uint8_t kind, std::uint8_t one);
inline constexpr Signature kMoveToSlot{"Move a piece into a carrier slot", "48 89 5C 24 08 57 48 83 EC 20 48 8B 49 50 48 8B FA 41 0F B6 D0"};
inline constexpr std::uint8_t kBackSlot = 1;
// Zero when the piece fits the slot.
using PieceFits = std::uint8_t(std::uintptr_t piece, std::uintptr_t slot);
inline constexpr Signature kPieceFits{"Does a piece fit a slot", "48 89 74 24 10 57 48 83 EC 30 48 8B FA 48 8B F1 48 85 D2 75 0D"};

inline constexpr std::uint64_t kNoPiece = ~std::uint64_t{0};

struct CargoTables {
    std::uintptr_t pad_operator;
};
std::optional<CargoTables> ResolveCargoTables() noexcept;

// Use the game's manager lookup from the local hand callbacks on the game's thread.
using FindCargoPiece = std::uintptr_t(std::uintptr_t manager, const std::uint64_t* id);
inline constexpr Signature kFindCargoPiece{
    "Find a piece by id",
    "48 89 5C 24 08 57 48 83 EC 30 48 8B DA 48 8B F9 48 8D 91 38 67 03 00 48 8D 4C 24 20 E8 ?? ?? ?? ?? 48 8B 13 48 83 FA FF 74 7A"};
inline constexpr Signature kCargoManagerLoad{
    "DSBaggageManager SetPlacePositionForGroundBaggage, handler",
    "48 8B 05 ?? ?? ?? ?? C6 80 90 66 03 00 01 C5 FC 10 01 C5 FC 11 80 98 66 03 00"};
struct CargoLookup {
    std::uintptr_t global, table;
    FindCargoPiece* find;
};
std::optional<CargoLookup> ResolveCargoLookup(const void* load, FindCargoPiece* find) noexcept;

struct CargoPieceFrame {
    bool held;  // false means the piece has no carrier slot
    BodyFrame world;
};
// The exact piece in this hand or free in the world, with an independent native transform. No address leaves the read.
std::optional<CargoPieceFrame> ReadCargoPiece(const CargoLookup& lookup, std::uint64_t id, std::uintptr_t hand_slot) noexcept;

struct LoosePiece {
    std::uintptr_t piece;
    std::uint64_t id;
    std::array<double, 3> at;  // in the world
};
inline constexpr std::size_t kMostLoose = 64;
struct LoosePieces {
    std::array<LoosePiece, kMostLoose> pieces{};
    std::size_t count = 0;
};
// The pieces the game lists around the player for its buttons that lie free: on no carrier, in a state its own hands take.
// The nearest come first in no particular order; past kMostLoose the rest are left out.
std::optional<LoosePieces> ReadLoosePieces(std::uintptr_t player, const CargoTables& tables) noexcept;

// The piece's entity in the world, and the corners of its own box along the entity's axes, as the game keeps them.
struct PieceBox {
    BodyFrame world;
    core::Vec3 low, high;
};
std::optional<PieceBox> ReadPieceBox(std::uintptr_t piece, std::uint64_t id) noexcept;

// What the game's list of loose pieces goes by. `flags` and `moves` are +0xE8 and +0xEC, two words of bits. Its filter (0x12389F0) refuses
// a piece with bit 27 of the first, or with bit 1 or 6 of the second. What they are in flight is for the trial aircatch to say.
struct LooseState {
    std::uint8_t state;
    std::uint32_t flags, moves;
    bool in_slot;
    bool Takeable() const { return !in_slot && state != 0 && state != 3; }
    bool operator==(const LooseState&) const = default;
};
std::optional<LooseState> ReadLooseState(std::uintptr_t piece, std::uint64_t id) noexcept;

// The pick-up part of a hand, at plugin +0x150, and which hand it is: 0 left, 1 right.
struct PickupPart {
    std::uintptr_t address;
    int side;
};
// The pick-up part of this plugin, when it is one of the player's hands.
std::optional<PickupPart> PlayersPickup(const void* plugin, std::uintptr_t player) noexcept;
// Nothing else waits in this part and nothing holds it up, so a request would be the next thing it takes.
bool Idle(std::uintptr_t pickup) noexcept;
// The pieces the other hand is taking or has been asked for, kNoPiece for none.
std::array<std::uint64_t, 2> OtherHandWants(std::uintptr_t pickup, std::uintptr_t player) noexcept;
// Writes the request. Only on the game's thread, right before the part's try, and only when Idle.
void Ask(std::uintptr_t pickup, std::uint64_t id) noexcept;
// Right after that try: true when the part took the request. Otherwise it is withdrawn, so no piece jumps in later.
bool Settle(std::uintptr_t pickup, std::uint64_t id) noexcept;

// The first piece in a slot, or zero.
std::uintptr_t FirstPiece(std::uintptr_t slot) noexcept;
// The entities that the game draws for all pieces in his hands and on his arms and waist, as many as there is room for. None of
// his back. A hand can hold several, one on the other.
std::size_t PiecesAtHand(std::uintptr_t player, const HandTables& tables, std::span<const void*> found) noexcept;
std::size_t PiecesOnBack(std::uintptr_t player, const HandTables& tables, std::span<const void*> found) noexcept;  // and those of his back
// Those on his left (0) or right (1) arm alone.
std::size_t PiecesOnArm(std::uintptr_t player, int side, const HandTables& tables, std::span<const void*> found) noexcept;
std::size_t PiecesAtWaist(std::uintptr_t player, const HandTables& tables, std::span<const void*> found) noexcept;
// The pieces that the player wears on his upper arms and at his waist, each with the kind of its slot. A slot can hold a stack.
struct WornPiece {
    std::uintptr_t piece;
    std::uint64_t id;
    std::uint8_t kind;
};
struct WornPieces {
    std::array<WornPiece, 16> pieces{};
    std::size_t count = 0;
};
WornPieces ReadWornPieces(std::uintptr_t player, const HandTables& tables) noexcept;
// Those, after the pieces on his back: all that he carries and that a hand can be given. The count, no more than there is room for.
std::size_t PiecesCarried(std::uintptr_t player, const HandTables& tables, std::span<WornPiece> found) noexcept;
struct CarriedPiecesRead {
    std::optional<std::size_t> total;   // native total from all five slots
    bool complete = false;             // all entries and their ownership agreed with that total
};
CarriedPiecesRead ReadCarriedPieces(std::uintptr_t player, const HandTables& tables, std::span<WornPiece> found) noexcept;
// Those of one slot, which can be a vehicle's.
std::size_t PiecesInSlot(std::uintptr_t slot, std::uint8_t kind, std::span<WornPiece> found) noexcept;
// The same 64-bit identity used for pickup, hand holding and release. kNoPiece if unreadable.
std::uint64_t PieceId(std::uintptr_t piece) noexcept;
// A slot's size units and its number of pieces are independent. No pointers leave a read.
struct SlotPieces {
    std::array<std::uint64_t, 256> ids{};
    std::uint16_t count = 0, units = 0;
    bool Has(std::uint64_t id) const noexcept;
    bool operator==(const SlotPieces&) const = default;
};
struct CargoInventory {
    SlotPieces back, left, right;
    bool Unique() const noexcept;
    bool operator==(const CargoInventory&) const = default;
};
std::optional<std::uint16_t> SlotPieceCount(std::uintptr_t slot) noexcept;
std::optional<SlotPieces> ReadSlotPieces(std::uintptr_t slot) noexcept;
std::optional<CargoInventory> ReadCargoInventory(std::uintptr_t player, const HandTables& tables) noexcept;
// Only a single, named piece still in its own hand slot can supply its world position.
std::optional<std::array<double, 3>> HeldPlace(std::uintptr_t player, int side, const HandTables& tables,
                                              std::uint64_t id) noexcept;

// Which of the player's hands this holding part is, 0 left and 1 right.
std::optional<int> PlayersHolding(const void* holding, std::uintptr_t player) noexcept;
// The piece the holding part knows it holds, or kNoPiece.
std::uint64_t HeldPiece(const void* holding) noexcept;
// The game holds a piece until a frame of its put-down animation, or until that has run for too long. Once this piece is
// going down to the world, let that time be over, so the game's own release and clean-up run on its next update.
bool HastenPutDown(void* holding, std::uint64_t id) noexcept;
bool CanStowHeld(const void* holding, std::uintptr_t player, int side, std::uint64_t id,
                 const HandTables& tables, PieceFits* fits) noexcept;
bool QueueBackpack(void* holding, std::uint64_t id, StowRequest* request) noexcept;

struct ReleaseBlock {
    std::array<std::byte, 0x54> bytes{};
};
// Only the ordinary release of a single matching piece into the world. Preserve the game's block. With a `thrower`, his handle, the
// piece strikes whoever it flies into, as a throw of the game's own does (0x11B6A00). The hand's own release says that nobody threw it.
bool WithThrow(std::uintptr_t slot, std::uint64_t id, const void* block, core::Vec3 velocity,
               ReleaseBlock& copy, core::Vec3 spin = {}, std::optional<std::uint64_t> thrower = {}) noexcept;
std::optional<std::uint64_t> PlayerHandle(std::uintptr_t player) noexcept;
// The game's list of blows, from the instruction that reads it, and whether the one of a thrown piece is in it. The flying piece looks
// that blow up for the one who threw it and would read from nowhere without it.
inline constexpr Signature kAttackList{"List of blows, read for a new one", "4C 8B 15 ?? ?? ?? ?? 66 89 75 EC 4D 85 D2 74 ?? 49 63 42 20"};
bool HasThrownBlow(const void* instruction) noexcept;
using ReleaseHeld = void(void* holding);
using ReleaseSlot = bool(std::uintptr_t slot, const void* block);
// Lets a held piece go to the world in this frame, once the game has taken the request to put it down. The put-down would carry
// it along for two or three frames more, round to where the arm swings out. When a piece leaves a hand in another way the game
// finds the hand empty and ends the holding state (0x10D9450, 0x10D8620), and so it does here. Only on the game's thread, before
// the update of this holding part. False when the game has another plan for the piece: it then goes the way of a put-down.
bool LetGoNow(ReleaseHeld* release, void* holding, std::uintptr_t player, int side, std::uint64_t id, const HandTables& tables) noexcept;
inline constexpr Signature kReleaseHeld{
    "Player's release of a held piece", "40 55 41 54 48 8D AC 24 48 E0 FE FF B8 B8 20 01 00 E8"};
inline constexpr Signature kReleaseSlot{
    "Release the pieces of a slot", "4C 8B DC 55 57 49 8D AB 38 FF FF FF 48 81 EC B8 01 00 00 48 8B 05"};

}  // namespace decima
