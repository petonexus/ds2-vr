// Which way the game's own camera looks. Only on the thread that updates it, around CameraModeUpdate.
#pragma once

#include <cstdint>
#include <optional>
#include <span>

#include "decima/signatures.h"

namespace decima {

// Once per frame for the player's camera. It adds the stick to the direction, keeps the pitch within its limits and places
// the camera. The body of the player then turns to the same heading.
using CameraModeUpdate = void(void* mode, float seconds);
inline constexpr Signature kCameraModeUpdate{
    "CameraModeUpdate",
    "40 53 57 48 81 EC C8 00 00 00 C5 F8 29 B4 24 A0 00 00 00 C5 78 29 54 24 60 C4 41 28 57 D2 C4 C1 78 2E CA"};

// Radians: up, and to the left of the world's +Y, whatever the last ride left under the game's own angles.
struct CameraLook {
    float pitch, heading;
};

// The table of the first-person module, when the match of the signature is where this build has it. Zero otherwise.
std::uintptr_t FirstPersonModule(const void* signature_match) noexcept;
// Empty unless the player is on foot in first person, or at a place of his room (`room`), whose pod asks for a set of its own.
std::optional<CameraLook> ReadLook(const void* mode, std::uintptr_t first_person, bool room = false) noexcept;
// Where the vehicle points that the game asks its camera to turn with, or that it still keeps under those angles. For the
// report: ReadLook and WriteLook already allow for it.
std::optional<float> RideBaseHeading(const void* mode) noexcept;
// Whether the picture comes from the player's camera in one of the ways of playing: first person, over the shoulder, around
// the player or on a zipline. False while a scene brings a camera of its own, or takes this one along. At a place of the player's
// room (`room`) the game's camera of that place counts too: the forced first person goes before it in the game's own order.
bool PlayersOwnView(const void* mode, bool room = false) noexcept;
// The player whose camera this is, or null.
const void* PlayerOf(const void* mode) noexcept;
// OnFeet: a short act of a walker who goes on seeing through his own eyes, such as a blow or a pickup. On a ladder he does too.
// Care: he stands and holds the pod, and the game's camera looks at it. Stumble: he slips, stumbles or loses the ground as he walks.
enum class CameraAction : std::uint8_t { Other, Basic, Rest, Jump, OnFeet, Care, Ladder, Stumble, StepOn };
// The action of a caller-verified local player that can affect camera posture.
CameraAction CameraActionOf(const void* player) noexcept;
// What the wheel of items, once open, stays over: his walk with its stumbles, and the short acts of a walker. It opens over Basic alone.
constexpr bool KeepsWheel(CameraAction action) noexcept {
    return action == CameraAction::Basic || action == CameraAction::OnFeet || action == CameraAction::StepOn || action == CameraAction::Stumble;
}

// Rest readiness shared with two other callers. Only the automatic rest call site may use a fresh headset turn.
using RestReady = bool(const void* readiness, bool allow_shelter);
inline constexpr Signature kRestReady{
    "Player automatic rest readiness", "48 83 EC 28 83 B9 5C 04 00 00 00 44 0F B6 CA 0F 85 F5 00 00 00 44 8B 81 44"};
bool IsRestReady(const void* match) noexcept;
bool IsAutomaticRestCaller(std::uintptr_t module, std::span<void* const> stack) noexcept;
bool AutomaticRestCaller() noexcept;
bool OwnAutomaticRest(const void* readiness, const void* player) noexcept;
void WriteLook(void* mode, CameraLook look) noexcept;  // of a camera that ReadLook just gave

// The game's camera of a player who is out of his body, on the way back after a death. It is his own eyes there, with nothing of him
// before them, and keeps its look where the walk does. Empty for every other camera, and while a scene has one.
std::optional<CameraLook> ReadLookOutside(const void* mode) noexcept;
void WriteLookOutside(void* mode, CameraLook look) noexcept;  // of a camera that ReadLookOutside just gave

// The game takes its first person for a moment of looking around: it raises a flag on the player that turns the body with
// the camera, which we want, and shuts out the straps, the dodge and about forty other actions, which we do not. These two
// functions ask the flag for every action, so it is down while they run.
using ActionGate = bool(void* action);
inline constexpr Signature kActionBlocked{"PlayerAction is blocked", "40 53 48 83 EC 20 33 D2 48 8B D9 E8 ?? ?? ?? ?? 84 C0 74 08 B0 01"};
inline constexpr Signature kActionCanStart{"PlayerAction can start", "48 8B 41 28 83 B8 4C 75 00 00 00 75 25 83 B8 50 75 00 00 00 75"};
// Whether a hand may take a piece now, for the game's own buttons that pick up with one hand. The second asks the same of the
// part that collects, for its own buttons, and for a hand's pick-up that its "is blocked" holds back. Both say no while the
// flag is up.
using PickupGate = bool(void* part);
inline constexpr Signature kHandMayPickUp{
    "Hand may pick up now", "48 89 5C 24 10 48 89 74 24 18 57 48 83 EC 20 48 8B 79 20 48 8B D9 83 BF 48 75 00 00 01"};
inline constexpr Signature kHandMayCollect{
    "Hand may collect now", "48 89 5C 24 10 57 48 83 EC 20 48 8B D9 48 8B 49 18 8B 81 E8 05 00 00 84 C0 0F 88"};
// Gates that some actions keep for themselves, each closed by the flag in the same way. The whole-body pick-up, which takes
// the Pickup button, has its own "is blocked", and what it does with that button gives up while the flag is up. The states
// that put the backpack on again take PickupBackpack only when their own gate says yes.
inline constexpr Signature kPickupBlocked{
    "Pickup action is blocked", "40 53 48 83 EC 20 33 D2 48 8B D9 E8 ?? ?? ?? ?? 84 C0 48 8B 43 50 48 8B 88 A8 02 00 00"};
using PickupButton = void(void* action, int function, void* out);
inline constexpr Signature kPickupButton{
    "Pickup action, the Pickup button",
    "40 53 56 57 41 56 B8 08 82 04 00 E8 ?? ?? ?? ?? 48 2B E0 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 84 24 B0 81 04 00 4D 8B F0"};

// The gate of the backpack, 0x117B7C0, is not hooked itself: two of its callers keep R9 across it, which a hook would not
// keep. These are the three slots of the state that ask it, each an ordinary call.
using BackpackTakes = bool(void* state, int function);
inline constexpr Signature kBackpackTakes{
    "Backpack on again, takes a button", "48 83 EC 28 44 8B CA E8 ?? ?? ?? ?? 84 C0 74 ?? 41 81 F9 B4 00 00 00 0F 94 C0"};
using BackpackStartsBy = bool(void* state, int function, void* more);
inline constexpr Signature kBackpackStartsBy{
    "Backpack on again, starts by a button",
    "48 89 5C 24 08 57 48 83 EC 20 49 8B D8 44 8B CA 48 8B F9 E8 ?? ?? ?? ?? 84 C0 0F 84"};
using BackpackStarts = bool(void* state);
inline constexpr Signature kBackpackStarts{
    "Backpack on again, starts",
    "40 53 48 81 EC 90 00 00 00 80 B9 B1 01 00 00 04 48 8B D9 75 ?? 48 8B 81 88 00 00 00 66 C7 80 1A"};
// The natural action's own look at the Pickup button, and the vehicle action's at Vehicle_Pickup, for a piece to take: it gives
// up before it looks while the flag is up. Whether it is how people's offers are taken is not known. It fills the record, calls
// back for each piece, scales by the float when there is one, and says in the byte when a piece cannot be carried.
using NaturalPickup = bool(void* action, std::uintptr_t unused, void* record, void* each, float* scale, bool* cannot);
inline constexpr Signature kNaturalPickup{
    "Natural action, the Pickup button",
    "40 53 56 57 41 54 41 55 41 56 41 57 48 81 EC D0 01 00 00 48 8B 84 24 30 02 00 00 48 8B F1 48 89 44 24 70 4D 8B F9"};
// The use of a place answers every button with a refusal (0xB) while the flag is up, before it looks at any place, so no
// place that a button uses works in first person. Whether people's offers are such places is not known.
using PlaceButton = int(void* action, int function);
inline constexpr Signature kUseLocationButton{
    "UseLocation action, a button",
    "48 89 5C 24 18 55 48 83 EC 30 8B EA 48 8B D9 E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? 80 7B 08 00"};

// Fighting by hand. Its gate, 0xFE1190 (cooldown, locks, no gun ready, no guard in progress), also refuses while the flag is
// up, so no strike starts in first person. The gate is not hooked itself: three of its eleven calls keep a register across it,
// which a hook would not keep. The ten functions that hold the eleven calls are hooked instead, each an ordinary call: the
// fighting plugin's try-start (slot 1) and its look at the Melee and Action buttons (slot 34); the slots of five states of
// special moves that take the Melee button or start; and what the states of a gun drawn and aimed ask in their updates. The
// plugin is a move's state's at +0x190 and a gun's state's at +0x150.
using FightingTryStart = bool(void* plugin);
// The request chosen by the plugin after its native try-start returned true.
std::optional<std::uint8_t> FightingMove(const void* plugin) noexcept;
const char* FightingMoveName(std::uint8_t request) noexcept;
inline constexpr Signature kFightingTryStart{
    "DSPlayerFastAttackActionPlugin try-start",
    "40 53 48 83 EC 30 48 8B 41 28 48 8B D9 C5 FA 10 81 68 01 00 00 C5 F8 29 74 24 20 C5 C8 57 F6 C5"};
using FightingLook = bool(void* plugin, int function, void* record);
inline constexpr Signature kFightingLook{
    "DSPlayerFastAttackActionPlugin, a button",
    "40 53 56 57 41 54 41 55 41 56 41 57 48 81 EC 80 01 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 84"};
using FightingStartsBy = bool(void* state, int function, void* more);
using FightingStarts = bool(void* state);
inline constexpr Signature kGloveChargeStartsBy{
    "DSPlayerCombatPowerGloveChargeState, starts by a button",
    "48 89 5C 24 10 55 48 8D 6C 24 A9 48 81 EC D0 00 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 45 4F 48"};
inline constexpr Signature kGloveChargeStarts{
    "DSPlayerCombatPowerGloveChargeState, starts",
    "40 53 48 83 EC 20 48 8B D9 48 8B 89 90 01 00 00 E8 ?? ?? ?? ?? 84 C0 74 1F 48 8B CB E8 ?? ?? ?? ?? 84"};
inline constexpr Signature kCounterShockStarts{
    "DSPlayerCounterShockState, starts",
    "48 8B C4 48 89 58 08 57 48 81 EC B0 00 00 00 48 8B B9 B8 00 00 00 48 8B D9 C5 F8 29 70 E8 C5 F8"};
inline constexpr Signature kKickStartsBy{
    "DSPlayerKickState, starts by a button",
    "48 89 74 24 18 57 48 81 EC E0 00 00 00 49 8B F8 48 8B F1 81 FA BD 00 00 00 0F 85 ?? ?? ?? ?? 48"};
inline constexpr Signature kShakeOffStartsBy{
    "Shake-off state, starts by a button",
    "40 53 48 83 EC 20 49 8B D8 81 FA BD 00 00 00 75 3F 48 8B 89 90 01 00 00 E8 ?? ?? ?? ?? 84 C0 74"};
inline constexpr Signature kSwingStartsBy{
    "Swing state, starts by a button",
    "48 89 5C 24 20 57 48 83 EC 30 49 8B F8 48 8B D9 C5 F8 29 74 24 20 81 FA BD 00 00 00 0F 85 ?? ?? ?? ?? 48"};
using GunMayStrike = bool(void* state);
inline constexpr Signature kAimedMayStrike{
    "DSPlayerWeaponADSState, may strike",
    "48 89 5C 24 18 55 56 57 48 83 EC 20 48 8B F9 48 8B 89 50 01 00 00 80 79 08 00 75 13 80 79 09 00"};
inline constexpr Signature kReadyMayStrike{
    "DSPlayerWeaponReadyState, may strike",
    "48 89 5C 24 10 48 89 6C 24 18 56 57 41 56 48 83 EC 20 48 8B E9 48 8B 89 50 01 00 00 80 79 08 00"};

// The sprint. Each state of walking (idle, move, dash, turn, the short move to idle, crouch dash and aim) asks in its update
// whether the body strafes with the camera, as it does when aiming. The flag says yes, and then each of them hands over to the aim
// state, which never sprints. So these updates, slot 14 of each state, run with the flag down while the game has the player at
// the sprint's level, which the aim state sets once the sprint is asked for and allowed: a frame later the walk goes on to the dash.
// Hook these and not that question, `PlayerBody strafes` at 0xFB0A70: it is a leaf with a private calling convention, and its
// callers keep registers across the call, which no detour keeps.
inline constexpr Signature kIdleUpdate{
    "DSPlayerIdleState update", "4C 8B DC 49 89 73 20 57 48 81 EC D0 00 00 00 C4 C1 78 29 7B D8 48 8B 05 ?? ?? ?? ?? 48 33 C4"};
inline constexpr Signature kMoveUpdate{
    "DSPlayerMoveState update", "4C 8B DC 56 57 48 81 EC C8 00 00 00 C4 41 78 29 53 98 48 8B 05 ?? ?? ?? ?? 48 33 C4"};
inline constexpr Signature kDashUpdate{
    "DSPlayerDashState update", "48 89 5C 24 10 57 48 83 EC 30 48 8B F9 48 8B 89 90 01 00 00 C5 F8 29 74 24 20"};
inline constexpr Signature kTurnUpdate{
    "DSPlayerTurnState update", "40 53 56 57 48 83 EC 30 48 8B 81 A0 00 00 00 48 8B F9 C5 F8 29 74 24 20"};
inline constexpr Signature kLittleMoveToIdleUpdate{
    "DSPlayerLittleMoveToIdleState update",
    "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 48 83 EC 30 48 8B F9 BA 05 00 00 00"};
inline constexpr Signature kAimUpdate{
    "DSPlayerAimState update", "4C 8B DC 56 48 81 EC 00 01 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 44 24 60"};
inline constexpr Signature kCrouchDashUpdate{
    "DSPlayerCrouchDashState update", "48 83 EC 38 48 89 5C 24 48 48 89 7C 24 30 48 8B F9 48 8B 89 90 01 00 00"};

using ActionFlags = volatile long;
ActionFlags* PlayerFlags(const void* mode) noexcept;  // of a camera that ReadLook just gave, or null
ActionFlags* FlagsOfAction(const void* action) noexcept;
ActionFlags* FlagsOfPickup(const void* part) noexcept;   // of the pick-up part of a hand, or null
ActionFlags* FlagsOfCollect(const void* part) noexcept;  // of the part that collects, or null
ActionFlags* FlagsOfBackpackState(const void* state) noexcept;  // of a state that puts the backpack on again, or null
ActionFlags* FlagsOfPickupButton(const void* action) noexcept;  // the word the Pickup button of the whole-body pick-up reads
ActionFlags* FlagsOfFightingState(const void* state) noexcept;   // of a state of a special move: its fighting plugin's, or null
ActionFlags* FlagsOfGunState(const void* state) noexcept;        // of a state of a drawn gun: its fighting plugin's, or null
// The flags of the player of a state of walking while the game has it at the sprint's level, else null. Only the game's own word:
// a click it refuses, with a weapon out say, leaves the walk as it is.
ActionFlags* FlagsOfSprintingState(const void* state) noexcept;

// The board camera can stay active after getting off. Only a rider owns the board controls.
enum class BoardView { Other, Riding, OnFoot };
BoardView BoardViewOf(const void* mode, std::uintptr_t first_person, const void* player) noexcept;
// The rider's camera set that the first-person module picks for a vehicle, by the kind in the first byte of its reference: a
// motorcycle's, a truck's or the board's. Zero for every other vehicle.
constexpr std::uint16_t SeatSet(std::uint64_t vehicle) noexcept {
    return vehicle >> 56 == 0x0D ? 181 : vehicle >> 56 == 0x0E ? 182 : vehicle >> 56 == 0x10 ? 183 : 0;
}
// The subjective camera's selection input. The native activation maps an empty vehicle reference to classification 0xff.
struct BoardSelection {
    const void *module, *player, *controller, *parameters;
    std::uint64_t vehicle;
    std::uint32_t action, flags;
    std::uint16_t set, request;
    std::uint8_t classification, priority;
    bool transition;

    bool SameOwner(const BoardSelection& other) const noexcept;
    bool Walking() const noexcept;
    bool Seated() const noexcept;  // the module still has a vehicle's set, with the kind that goes with it
    bool CanRefresh() const noexcept;
    bool Applied() const noexcept;
    bool CanStartMount() const noexcept;
    bool BoundMount(std::uint64_t target) const noexcept;
    bool CanRefreshMount(std::uint64_t target) const noexcept;
    bool MountApplied(std::uint64_t target) const noexcept;
};

using SubjectiveParameter = std::uint16_t(void* module, void* blend);
inline constexpr Signature kSubjectiveParameter{
    "DSSubjectiveCamera parameter selection",
    "48 8B C4 53 56 48 81 EC 88 00 00 00 48 89 68 10 48 8B D9 48 89 78 E8 B9 B0 00 00 00"};
bool IsSubjectiveParameter(const void* place, std::uintptr_t first_person) noexcept;
std::optional<BoardSelection> ReadBoardSelection(const void* mode, std::uintptr_t first_person) noexcept;
bool WriteBoardExitLook(void* mode, std::uintptr_t first_person, const BoardSelection& owner,
                        std::uint16_t selected, CameraLook look) noexcept;
// Refreshes only the verified module's saved vehicle classification. Restore only our own temporary value.
bool ChangeBoardClassification(const void* mode, std::uintptr_t first_person, const BoardSelection& owner,
                               bool restore) noexcept;
// Native queue shared by camera clips. Only the verified board-mount call is eligible to be omitted.
using QueueCameraClip = void(void* service, std::uint32_t clip, std::uint32_t kind, std::uint32_t flags,
                             const void* vehicle, bool delayed);
inline constexpr Signature kQueueCameraClip{
    "DSCameraService QueueCameraClip",
    "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 48 83 EC 20 48 8D B9 50 03"};
bool IsBoardMountQueue(const void* place) noexcept;
bool IsBoardMountCaller(std::uintptr_t base, std::span<void* const> stack) noexcept;
bool BoardMountCaller() noexcept;
bool BoardMountSelectorCaller() noexcept;
bool BoardMountClip(std::uint32_t clip, std::uint32_t kind, std::uint32_t flags, bool delayed) noexcept;
// Getting off a truck or a motorcycle asks for a clip of its own from the same queue, and getting off the board for none. Above
// 18 km/h the same button jumps off, in a state of its own with clips of its own.
bool IsTruckExitQueue() noexcept;
bool IsTruckExitCaller(std::uintptr_t base, std::span<void* const> stack, std::uint32_t clip) noexcept;
bool TruckExitCaller(std::uint32_t clip) noexcept;
bool TruckExitClip(std::uint32_t clip, std::uint32_t flags, bool delayed) noexcept;
bool JumpOffClip(std::uint32_t clip) noexcept;
// The scenes that two actions on foot ask of the same queue: stepping onto a ladder, and taking a heavy gun off the ground. Both
// actions go by their own animation and only end the scene as they leave, so neither waits for one that never began.
bool AreFootSceneQueues() noexcept;
bool FootScene(std::uint32_t clip, std::uint32_t flags, const void* vehicle, bool delayed) noexcept;
bool IsFootSceneCaller(std::uintptr_t base, std::span<void* const> stack, std::uint32_t clip) noexcept;
bool FootSceneCaller(std::uint32_t clip) noexcept;
// The six marks of the queue, the first in the lowest byte: a clip, the end of one, the end of one in its own time, a clip as
// described, a turn for the camera of a mode and the game's one clip of its own. All bits set when they cannot be read.
std::uint64_t CameraQueueMarks(const void* service) noexcept;
// Whether one of them is a scene that has yet to begin. The end of a scene that is over and a turn for another camera, which may
// wait for as long as first person goes on, take nothing away from a scene that stays out.
bool CameraSceneWaits(std::uint64_t marks) noexcept;
bool BoardMountQueueAllowed() noexcept;
// This vehicle asks for the scene, and no other scene waits.
bool MatchBoardMountQueue(const void* service, const void* vehicle, std::uint64_t target) noexcept;
bool ChangeMountClassification(const void* mode, std::uintptr_t first_person, const BoardSelection& owner,
                               std::uint64_t target, bool restore) noexcept;

// Read-only camera evidence for a possible board entry, including other modules attached to the same player's mode.
struct BoardEntryView {
    const void* module;
    std::uint32_t action, flags;
    std::uint16_t set, request;
    std::uint8_t kind, priority;
    std::optional<std::uint8_t> classification, vehicle_type;
    bool own, module_player, pending, alternate, parameter_locked;
    bool operator==(const BoardEntryView&) const = default;
};
std::optional<BoardEntryView> ReadBoardEntryView(const void* mode, std::uintptr_t first_person, const void* player) noexcept;
// A truck or motorbike first-person set, only while the local controller is still driving.
std::uint16_t WheeledViewOf(const void* mode, std::uintptr_t first_person, const void* player) noexcept;

inline constexpr Signature kVehicleExit{
    "Vehicle drive state, check for exit",
    "48 89 5C 24 10 57 48 83 EC 20 48 8B 81 90 00 00 00 48 8B D9 48 8B 88 A8 02 00 00 48 85 C9 74 0D F6 81 D0 05 00 00 04"};
ActionFlags* VehicleExitFlags(const void* state, const void* player) noexcept;

struct RopeTables;
using GroundRopeUpdate = void(void* state, float seconds);
inline constexpr Signature kGroundRopeUpdate{
    "RopePlay state, ground movement update",
    "48 89 5C 24 18 57 48 81 EC C0 00 00 00 C5 78 29 54 24 70 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 44 24 60 48 8B D9"};
ActionFlags* GroundRopeWalkFlags(const void* state, const void* player, const RopeTables& tables) noexcept;

class LookingAroundAside {
public:
    explicit LookingAroundAside(ActionFlags* flags) noexcept;  // null does nothing
    ~LookingAroundAside();
    LookingAroundAside(const LookingAroundAside&) = delete;
    LookingAroundAside& operator=(const LookingAroundAside&) = delete;

private:
    ActionFlags* flags_;
};

}  // namespace decima
