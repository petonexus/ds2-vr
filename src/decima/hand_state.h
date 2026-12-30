// What the game has put into the player's hands, and what the body is doing.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace decima {

struct HandTables {
    std::uintptr_t carrier, parameters, controller;
};

struct HandState {
    std::array<bool, 2> cargo{};     // left, right: a piece held in that hand
    std::int32_t action = 0;         // 1 is on foot
    std::array<std::uint32_t, 12> flags{};  // one bit for each thing the player can be doing
};
// The hands that hold something, left and right, so their fingers are the game's: cargo, a strap of the backpack, a weapon
// in the right one, or whatever a climb, a vehicle or a scene puts in both.
// For the pose alone, a confirmed board has no wheel to own the fingers of empty hands.
std::array<bool, 2> HoldingHands(const HandState& state, bool board_pose = false) noexcept;
// An established firearm pose can share an LT-dependent left strap flag during native aim entry.
std::array<bool, 2> FirearmSupportHands(const HandState& state) noexcept;
// The ladder action starts in the native ladder plugin, independently of wall climbing.
bool OnLadder(const HandState& state) noexcept;
bool OnRope(const HandState& state) noexcept;

struct RopeTables {
    HandTables hands;
    std::uintptr_t plugin, play;
};
std::optional<RopeTables> ResolveRopeTables() noexcept;
std::optional<int> AttachedRopeMode(std::uintptr_t player, const RopeTables& tables,
                                    const void* expected_state = nullptr) noexcept;
// Only an attached local RopePlay state in wall or suspended mode.
bool VerticalRope(std::uintptr_t player, const RopeTables& tables) noexcept;
bool OnZipline(const HandState& state) noexcept;
// A hit that the player took holds him: the game's Damage action, which it puts before every blow of his own.
bool Hurt(const HandState& state) noexcept;
// Whether the player has a weapon drawn (ATTACK_MODE, 98).
bool WeaponOut(const HandState& state) noexcept;
// Native warning only while the player is on foot in first person. No inferred lean direction.
bool UnstableBalance(const HandState& state) noexcept;
bool BackpackOn(const HandState& state) noexcept;
std::array<bool, 2> StrapHands(const HandState& state) noexcept;
std::array<bool, 2> GuardHands(const HandState& state) noexcept;
// The hands whose trigger the game offers a loose piece to. It refuses to guard with them meanwhile (0x102A460, 0x102AAE0).
std::array<bool, 2> CargoOffered(const HandState& state) noexcept;
bool CargoStrikeReady(const HandState& state, std::size_t side) noexcept;
bool Cuffed(const HandState& state) noexcept;  // the player uses the terminal on the wrists
// A free hand in first-person exploration, without a weapon or a competing balance or guard action.
bool CanGrabFromBack(const HandState& state, int side) noexcept;
bool CanStowOnBack(const HandState& state, int side) noexcept;

// Only in the build whose types these are.
std::optional<HandTables> ResolveHandTables() noexcept;
// `player` is the entity that owns the player's model. Nothing unless each of its parts is what it should be.
std::optional<HandState> ReadHandState(std::uintptr_t player, const HandTables& tables) noexcept;

enum class PlayerStance : std::uint32_t { Stand, Crouch };
struct StanceState {
    PlayerStance current, requested;
};
// The basic on-foot action can publish a requested stance before committing it.
std::optional<StanceState> ReadStance(std::uintptr_t player, const HandTables& tables) noexcept;
// The player's first slot of a kind (EDSBaggageSlotType: 1 the back, 8 the right hand, 9 the left), where the game looks for
// it: its own carrier first, then the ones that hang from it. Zero when there is none.
std::uintptr_t PlayerSlot(std::uintptr_t player, std::uint8_t kind, const HandTables& tables) noexcept;
// Find the same first slot of each kind in one complete pass. A zero entry after success means that kind is absent.
bool PlayerSlots(std::uintptr_t player, const HandTables& tables, std::span<const std::uint8_t> kinds,
                 std::span<std::uintptr_t> slots) noexcept;
// The occupied size units of the slot. The engine uses zero units for an empty hand.
std::optional<std::uint16_t> SlotUnits(std::uintptr_t slot) noexcept;
// READ in the file, EDSBaggageSlotType at 0x2E0EF08: RightArm, LeftArm, RightWaist, LeftWaist, RightHand, LeftHand.
inline constexpr std::uint8_t kRightArmSlot = 4, kLeftArmSlot = 5, kRightWaistSlot = 6, kLeftWaistSlot = 7;
// The slot of one hand, 0 left and 1 right.
constexpr std::uint8_t HandSlotKind(int side) noexcept { return side == 0 ? 9 : 8; }
std::uintptr_t HandSlot(std::uintptr_t player, int side, const HandTables& tables) noexcept;
// The player's carrier component, which the game's own slot moves take, or zero.
std::uintptr_t PlayerCarrier(std::uintptr_t player, const HandTables& tables) noexcept;

}  // namespace decima
