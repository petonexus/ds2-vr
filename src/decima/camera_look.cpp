#include "decima/camera_look.h"

#include <windows.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <intrin.h>

#include "core/pose.h"
#include "decima/hand_state.h"

namespace decima {
namespace {

constexpr std::size_t kActiveModule = 0x770, kParameterSet = 0x780, kLook = 0xF90;
constexpr std::size_t kBase = 0x9F0, kAskedBase = 0xA00, kBaseId = 0xA10, kBaseAsked = 0x214B;
constexpr std::uint32_t kVehicleBase = 0x2040BD48;  // the id under which the first-person module sets a vehicle's base
constexpr long kLookingAround = 4;  // SUBJECT_CAMERA, an action flag of DSPlayerParamComponent
constexpr std::uint16_t kOnFoot[]{176, 177};  // Subjective_Default, Subjective_NoFOVCurve
constexpr std::uint16_t kRoomPod = 185;  // Subjective_ShowBBInPrivateRoom
// The player's move level, in its parameters, is 3 for the sprint. The aim state sets it even with the flag up, once the sprint
// is asked for and the game allows it (no weapon that forbids it, no lock), so it is the game's own word that the player runs.
constexpr std::size_t kMoveLevel = 0x34C;
constexpr std::int32_t kSprintLevel = 3;

bool Read(const void* base, std::size_t offset, auto& value) noexcept {
    SIZE_T copied = 0;
    return base && ReadProcessMemory(GetCurrentProcess(), static_cast<const std::byte*>(base) + offset, &value, sizeof value, &copied) &&
           copied == sizeof value;
}

core::Vec3 Ahead(CameraLook look) {
    const float level = std::cos(look.pitch);
    return {-level * std::sin(look.heading), level * std::cos(look.heading), std::sin(look.pitch)};
}

bool IsRideBase(core::Quat base) {  // a vehicle's yaw and pitch, never a roll
    return std::abs(base.x * base.x + base.y * base.y + base.z * base.z + base.w * base.w - 1) < .002f &&
           std::abs(core::Rotate(base, {1, 0, 0}).z) < .02f;
}

// The game keeps its look on top of this turn. A vehicle sets it, and only a restart of the first-person module takes it
// out. A walk that goes on in the same module after the ride still has it under it.
std::optional<core::Quat> RideBase(const void* mode) noexcept {
    core::Quat base;
    std::uint32_t id = 0;
    if (!Read(mode, kBaseId, id) || id != kVehicleBase || !Read(mode, kBase, base) || !IsRideBase(base)) return {};
    return base;
}

// The walk goes along the camera's forward (0xF66280), so the heading has to come out right however steep the look is. The
// game holds the pitch on its base at 80 degrees, and straight down has no heading, so the look stays short of both.
CameraLook OnBase(core::Quat base, CameraLook world) {
    constexpr float kSteep = 1.39f;
    const auto top = core::Rotate(base, {0, 0, 1});
    const float lean = std::atan((top.y * std::cos(world.heading) - top.x * std::sin(world.heading)) / top.z);
    const float pitch = std::fmin(std::fmax(world.pitch, -kSteep - std::fmin(lean, 0.f)), kSteep - std::fmax(lean, 0.f));
    const auto ahead = core::Rotate(core::Conjugate(base), Ahead({pitch, world.heading}));
    return {std::asin(std::fmin(std::fmax(ahead.z, -1.f), 1.f)), std::atan2(-ahead.x, ahead.y)};
}

}  // namespace

std::uintptr_t FirstPersonModule(const void* signature_match) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<std::uintptr_t>(signature_match) == base + 0xF2C840 ? base + 0x3244D90 : 0;
}

std::optional<CameraLook> ReadLook(const void* mode, std::uintptr_t first_person, bool room) noexcept {
    const void* module = nullptr;
    std::uintptr_t table = 0;
    std::uint16_t set = 0;
    CameraLook look{};
    if (!first_person || !Read(mode, kActiveModule, module) || !Read(module, 0, table) || table != first_person ||
        !Read(mode, kParameterSet, set) || (set != kOnFoot[0] && set != kOnFoot[1] && !(room && set == kRoomPod)) ||
        !Read(mode, kLook, look) ||
        !std::isfinite(look.pitch) || !std::isfinite(look.heading)) return {};
    if (const auto base = RideBase(mode)) {
        const auto ahead = core::Rotate(*base, Ahead(look));
        return CameraLook{std::asin(std::fmin(std::fmax(ahead.z, -1.f), 1.f)), std::atan2(-ahead.x, ahead.y)};
    }
    return look;
}

std::optional<CameraLook> ReadLookOutside(const void* mode) noexcept {
    const void *module = nullptr, *component = nullptr, *scene = nullptr;
    std::uintptr_t table = 0;
    CameraLook look{};
    if (!Read(mode, kActiveModule, module) || !Read(module, 0, table) ||
        table != reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x3244A88 || !Read(mode, 0x2E28, component) ||
        !Read(component, 0x440, scene) || scene || !Read(mode, kLook, look) || !std::isfinite(look.pitch) ||
        !std::isfinite(look.heading)) return {};
    return look;
}

bool PlayersOwnView(const void* mode, bool room) noexcept {
    const void *module = nullptr, *component = nullptr, *other = nullptr;
    std::uint8_t kind = 0;
    if (!Read(mode, kActiveModule, module) || !Read(module, 0x10, kind) || !Read(mode, 0x2E28, component) ||
        !Read(component, 0x440, other)) return false;
    return !other && (kind == 6 || kind == 8 || kind == 9 || kind == 12 || (room && kind == 7));
}

const void* PlayerOf(const void* mode) noexcept {
    const void *module = nullptr, *player = nullptr;
    std::uintptr_t table = 0;
    const auto expected = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x3233158;  // DSPlayerEntity
    return Read(mode, kActiveModule, module) && Read(module, 0x18, player) && Read(player, 0, table) && table == expected
               ? player : nullptr;
}

CameraAction CameraActionOf(const void* player) noexcept {
    const void* controller = nullptr;
    std::uint32_t action = 0;
    if (!Read(player, 0x5658, controller) || !Read(controller, 0x7548, action)) return CameraAction::Other;
    switch (action) {  // EDSPlayerActionStateExported
        case 1: return CameraAction::Basic;
        case 7: return CameraAction::Care;  // CareForBB
        case 8: return CameraAction::Rest;
        case 13: return CameraAction::Jump;
        case 4: case 18: case 19: case 25: return CameraAction::OnFeet;  // Pickup, FastAttack, Parry, Damage
        case 22: return CameraAction::StepOn;  // onto an edge
        case 12: case 21: return CameraAction::Stumble;  // Natural (slips, slides, out of breath), Fall
        case 24: return CameraAction::Ladder;  // Elude
        default: return CameraAction::Other;
    }
}

bool IsRestReady(const void* match) noexcept {
    constexpr std::array<unsigned char, 19> kCall{
        0x48, 0x8B, 0x4B, 0x40, 0xB2, 0x01, 0xE8, 0x3F, 0xBD, 0xE4, 0xFF, 0x84, 0xC0, 0x0F, 0x84, 0x97, 0, 0, 0};
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    std::array<unsigned char, kCall.size()> call{};
    return base && reinterpret_cast<std::uintptr_t>(match) == base + 0xE6CA80 &&
           Read(reinterpret_cast<const void*>(base), 0x1020D36, call) && call == kCall;
}

static bool IsNearestGameCaller(std::uintptr_t module, std::span<void* const> stack, std::uintptr_t expected) noexcept {
    if (!module) return false;
    constexpr std::uintptr_t kCodeStart = 0x1000, kCodeEnd = 0x2C15E33;
    for (const auto* frame : stack) {
        const auto at = reinterpret_cast<std::uintptr_t>(frame);
        if (at >= module + kCodeStart && at < module + kCodeEnd) return at == module + expected;
    }
    return false;
}

bool IsAutomaticRestCaller(std::uintptr_t module, std::span<void* const> stack) noexcept {
    // Another native caller takes precedence even if nested in the automatic branch.
    return IsNearestGameCaller(module, stack, 0x1020D41);
}

bool AutomaticRestCaller() noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    void* stack[24]{};
    const auto depth = CaptureStackBackTrace(0, static_cast<DWORD>(std::size(stack)), stack, nullptr);
    return IsAutomaticRestCaller(base, {stack, depth});
}

bool IsBoardMountCaller(std::uintptr_t base, std::span<void* const> stack) noexcept {
    return IsNearestGameCaller(base, stack, 0xF9AFD1);
}

static bool BoardCameraCaller(std::uintptr_t expected) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    void* stack[24]{};
    const auto depth = CaptureStackBackTrace(0, static_cast<DWORD>(std::size(stack)), stack, nullptr);
    return IsNearestGameCaller(base, {stack, depth}, expected);
}

bool BoardMountCaller() noexcept { return BoardCameraCaller(0xF9AFD1); }
bool JumpOffClip(std::uint32_t clip) noexcept { return clip == 0x5CB62224 || clip == 0x683BE31A || clip == 0x25DFE2C4; }
static std::uintptr_t ExitCaller(std::uint32_t clip) noexcept { return JumpOffClip(clip) ? 0xF96763 : 0xF980BC; }
bool IsTruckExitCaller(std::uintptr_t base, std::span<void* const> stack, std::uint32_t clip) noexcept {
    return IsNearestGameCaller(base, stack, ExitCaller(clip));
}
bool TruckExitCaller(std::uint32_t clip) noexcept { return BoardCameraCaller(ExitCaller(clip)); }
bool BoardMountSelectorCaller() noexcept { return BoardCameraCaller(0xF2D09C); }

bool OwnAutomaticRest(const void* readiness, const void* player) noexcept {
    constexpr std::uint32_t kBasic = 1;  // EDSPlayerActionStateExported::Basic (ordinary on-foot control)
    const void *controller = nullptr, *parameters = nullptr, *candidate = nullptr;
    std::uint32_t action = 0;
    return Read(player, 0x5658, controller) && controller &&
           Read(readiness, 0xA8, candidate) && candidate == controller &&
           Read(player, 0x56C8, parameters) && parameters &&
           Read(readiness, 0xB0, candidate) && candidate == parameters &&
           Read(controller, 0x7548, action) && action == kBasic;
}

std::optional<float> RideBaseHeading(const void* mode) noexcept {
    auto base = RideBase(mode);
    std::uint8_t asked = 0;
    if (core::Quat now; Read(mode, kBaseAsked, asked) && asked == 1 && Read(mode, kAskedBase, now) && IsRideBase(now)) base = now;
    if (!base) return {};
    const auto ahead = core::Rotate(*base, {0, 1, 0});
    return std::atan2(-ahead.x, ahead.y);
}

void WriteLook(void* mode, CameraLook look) noexcept {
    if (const auto base = RideBase(mode)) look = OnBase(*base, look);
    std::memcpy(static_cast<std::byte*>(mode) + kLook, &look, sizeof look);
}

void WriteLookOutside(void* mode, CameraLook look) noexcept { std::memcpy(static_cast<std::byte*>(mode) + kLook, &look, sizeof look); }

namespace {

ActionFlags* Flags(const void* holder) noexcept {
    std::uintptr_t player = 0;
    return Read(holder, 0x2A8, player) && player ? reinterpret_cast<ActionFlags*>(player + 0x5D0) : nullptr;
}

bool Sprinting(const void* parameters) noexcept {
    std::int32_t level = 0;
    return Read(parameters, kMoveLevel, level) && level == kSprintLevel;
}

}  // namespace

ActionFlags* PlayerFlags(const void* mode) noexcept {
    const void *module = nullptr, *holder = nullptr;
    return Read(mode, kActiveModule, module) && Read(module, 0x28, holder) ? Flags(holder) : nullptr;
}

ActionFlags* FlagsOfAction(const void* action) noexcept {
    const void* holder = nullptr;
    return Read(action, 0x50, holder) ? Flags(holder) : nullptr;
}

ActionFlags* FlagsOfPickup(const void* part) noexcept {
    const void* holder = nullptr;
    return Read(part, 0x48, holder) ? Flags(holder) : nullptr;
}

ActionFlags* FlagsOfBackpackState(const void* state) noexcept {
    const void* holder = nullptr;
    return Read(state, 0x90, holder) ? Flags(holder) : nullptr;
}

ActionFlags* FlagsOfPickupButton(const void* action) noexcept {
    std::uintptr_t player = 0;
    return Read(action, 0x38, player) && player ? reinterpret_cast<ActionFlags*>(player + 0x5D0) : nullptr;
}

std::optional<std::uint8_t> FightingMove(const void* plugin) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    std::uintptr_t table = 0;
    std::uint8_t request = 0;
    if (!base || !Read(plugin, 0, table) || table != base + 0x323E4D0 || !Read(plugin, 0x11A, request)) return {};
    return request;
}

const char* FightingMoveName(std::uint8_t request) noexcept {
    switch (request) {
        case 0: return "";
        case 1:
        case 10: return "combo";
        case 2: return "cargo";
        default: return "other";
    }
}

ActionFlags* FlagsOfFightingState(const void* state) noexcept {
    const void* plugin = nullptr;
    return Read(state, 0x190, plugin) ? FlagsOfAction(plugin) : nullptr;
}

ActionFlags* FlagsOfGunState(const void* state) noexcept {
    const void* plugin = nullptr;
    return Read(state, 0x150, plugin) ? FlagsOfAction(plugin) : nullptr;
}

ActionFlags* FlagsOfCollect(const void* part) noexcept {
    std::uintptr_t player = 0;
    return Read(part, 0x18, player) && player ? reinterpret_cast<ActionFlags*>(player + 0x5D0) : nullptr;
}

ActionFlags* FlagsOfSprintingState(const void* state) noexcept {
    const void *holder = nullptr, *parameters = nullptr;
    if (!Read(state, 0xA8, parameters) || !Sprinting(parameters)) return nullptr;
    return Read(state, 0x90, holder) ? Flags(holder) : nullptr;
}

ActionFlags* GroundRopeWalkFlags(const void* state, const void* player, const RopeTables& tables) noexcept {
    if (!state || AttachedRopeMode(reinterpret_cast<std::uintptr_t>(player), tables, state) != 0) return nullptr;
    const void *walk_plugin = nullptr, *state_plugin = nullptr, *controller = nullptr, *walk_controller = nullptr;
    const void *holder = nullptr, *parameters = nullptr, *walk_parameters = nullptr;
    // RopePlay invokes the ground resolver with the action plugin's embedded move context at +0xA80.
    if (!Read(state, 0x190, walk_plugin) || !Read(state, 0x88, state_plugin) || walk_plugin != state_plugin ||
        !Read(state, 0xA0, controller) || !Read(walk_plugin, 0xA80, walk_controller) || walk_controller != controller ||
        !Read(walk_plugin, 0xAB0, holder) || !Read(state, 0xA8, parameters) || !parameters ||
        !Read(holder, 0x2A8, walk_parameters) || walk_parameters != parameters) return nullptr;
    return reinterpret_cast<ActionFlags*>(reinterpret_cast<std::uintptr_t>(parameters) + 0x5D0);
}

namespace {

struct RideView {
    std::uint16_t set;
    std::uint32_t action;
    bool driving;
};

RideView RideViewOf(const void* mode, std::uintptr_t first_person, const void* player, bool board) noexcept {
    const void *module = nullptr, *owner = nullptr, *controller = nullptr, *parameters = nullptr;
    std::uint16_t set = 0;
    std::uintptr_t table = 0;
    std::uint32_t action = 0, flags = 0;
    if (!first_person || !player || !Read(mode, kParameterSet, set) || (board ? set != 183 : set != 181 && set != 182 && set != 187) ||
        !Read(mode, kActiveModule, module) || !Read(module, 0, table) || table != first_person ||
        !Read(module, 0x18, owner) || owner != player || !Read(player, 0x5658, controller) ||
        !Read(controller, 0x7548, action) || !Read(player, 0x56C8, parameters) ||
        !Read(parameters, 0x5D0, flags) || !(flags & kLookingAround)) return {};
    return {set, action, (flags & (1u << 31)) != 0};
}

}  // namespace

std::uint16_t WheeledViewOf(const void* mode, std::uintptr_t first_person, const void* player) noexcept {
    const auto view = RideViewOf(mode, first_person, player, false);
    return view.action == 14 && view.driving ? view.set : std::uint16_t{};
}

BoardView BoardViewOf(const void* mode, std::uintptr_t first_person, const void* player) noexcept {
    // Subjective_Coffin (183), Subjective_Truck (182) and the motorcycle's (181) can outlive action 14. The player sees a pair
    // but the on-foot controls stay blocked.
    const auto cab = RideViewOf(mode, first_person, player, false);
    if ((cab.set == 181 || cab.set == 182) && cab.action == 1 && !cab.driving) return BoardView::OnFoot;
    const auto view = RideViewOf(mode, first_person, player, true);
    if (view.action == 14 && view.driving) return BoardView::Riding;
    if (view.action == 1 && !view.driving) return BoardView::OnFoot;
    return BoardView::Other;
}

bool IsSubjectiveParameter(const void* place, std::uintptr_t first_person) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const void* slot = nullptr;
    return base && first_person == base + 0x3244D90 && reinterpret_cast<std::uintptr_t>(place) == base + 0xE34B50 &&
           Read(reinterpret_cast<const void*>(first_person), 0x30, slot) && slot == place;
}

std::optional<BoardSelection> ReadBoardSelection(const void* mode, std::uintptr_t first_person) noexcept {
    BoardSelection view{};
    const void *context = nullptr, *holder = nullptr, *parameters = nullptr, *controller = nullptr, *pending = nullptr;
    std::uintptr_t table = 0;
    std::uint8_t script_camera = 0, parameter_locked = 0;
    if (!first_person || !PlayersOwnView(mode) || !Read(mode, kActiveModule, view.module) ||
        !Read(view.module, 0, table) || table != first_person || !Read(view.module, 8, context) || context != mode ||
        !(view.player = PlayerOf(mode)) || !Read(view.module, 0x20, view.controller) ||
        !Read(view.player, 0x5658, controller) || controller != view.controller ||
        !Read(view.module, 0x28, holder) || !Read(holder, 0x2A8, view.parameters) ||
        !Read(view.player, 0x56C8, parameters) || parameters != view.parameters ||
        !Read(view.controller, 0x7548, view.action) || !Read(view.parameters, 0x5D0, view.flags) ||
        !Read(view.parameters, 0xC68, view.vehicle) || !Read(view.module, 0x8C, view.classification) ||
        !Read(mode, kParameterSet, view.set) || !Read(mode, 0x79C, view.request) || !Read(mode, 0x7E6, view.priority) ||
        !Read(mode, 0x778, pending) || !Read(mode, 0x2D50, script_camera) ||
        !Read(mode, 0x210B, parameter_locked)) return {};
    view.transition = pending || script_camera || parameter_locked;
    return view;
}

bool BoardSelection::SameOwner(const BoardSelection& other) const noexcept {
    return module == other.module && player == other.player && controller == other.controller &&
           parameters == other.parameters;
}

bool BoardSelection::Walking() const noexcept {
    return action == 1 && (flags & (kLookingAround | (1u << 31))) == kLookingAround &&
           vehicle == UINT64_MAX && !transition;
}

bool BoardSelection::Seated() const noexcept { return set && set == SeatSet(std::uint64_t{classification} << 56); }

bool BoardSelection::CanRefresh() const noexcept { return Walking() && Seated() && request == 299 && !priority; }

bool WriteBoardExitLook(void* mode, std::uintptr_t first_person, const BoardSelection& owner,
                        std::uint16_t selected, CameraLook look) noexcept {
    if ((selected != kOnFoot[0] && selected != kOnFoot[1]) || !owner.CanRefresh() ||
        !std::isfinite(look.pitch) || !std::isfinite(look.heading)) return false;
    const auto current = ReadBoardSelection(mode, first_person);
    CameraLook prior{};
    if (!current || !current->SameOwner(owner) || !current->CanRefresh() || !Read(mode, kLook, prior) ||
        !std::isfinite(prior.pitch) || !std::isfinite(prior.heading)) return false;
    WriteLook(mode, look);
    return true;
}

bool BoardSelection::Applied() const noexcept {
    return Walking() && (set == kOnFoot[0] || set == kOnFoot[1]);
}

bool BoardSelection::CanStartMount() const noexcept {
    return Applied() && classification == 0xff && request == 299 && !priority;
}

bool BoardSelection::BoundMount(std::uint64_t target) const noexcept {
    return SeatSet(target) && vehicle == target && action == 14 && (flags & kLookingAround) &&
           request == 299 && !priority && !transition;
}

bool BoardSelection::CanRefreshMount(std::uint64_t target) const noexcept {
    return BoundMount(target) && (flags & (1u << 31)) &&
           (set == kOnFoot[0] || set == kOnFoot[1]) && classification == 0xff;
}

bool BoardSelection::MountApplied(std::uint64_t target) const noexcept {
    return BoundMount(target) && (flags & (1u << 31)) && set == SeatSet(target);
}

static bool CompareClassification(const void* module, char from, char to) noexcept {
    // Both values come from the native activation code. Never overwrite a newer value from the game.
    const auto field = reinterpret_cast<std::uintptr_t>(module) + 0x8C;
    MEMORY_BASIC_INFORMATION memory{};
    if (!VirtualQuery(reinterpret_cast<const void*>(field), &memory, sizeof memory) || memory.State != MEM_COMMIT ||
        (memory.Protect != PAGE_READWRITE && memory.Protect != PAGE_WRITECOPY)) return false;
    return _InterlockedCompareExchange8(reinterpret_cast<volatile char*>(field), to, from) == from;
}

bool ChangeBoardClassification(const void* mode, std::uintptr_t first_person, const BoardSelection& owner,
                               bool restore) noexcept {
    const auto current = ReadBoardSelection(mode, first_person);
    if (!owner.CanRefresh() || !current || !current->SameOwner(owner)) return false;
    if (restore) {
        if (current->set != owner.set) return false;
    } else if (!(current->CanRefresh() && current->classification == owner.classification) &&
               !(current->Applied() && current->classification == owner.classification &&
                                       current->request == 299 && !current->priority)) {
        return false;
    }
    const char on_foot = static_cast<char>(0xff), seat = static_cast<char>(owner.classification);
    return restore ? CompareClassification(current->module, on_foot, seat) :
                     CompareClassification(current->module, seat, on_foot);
}

bool ChangeMountClassification(const void* mode, std::uintptr_t first_person, const BoardSelection& owner,
                               std::uint64_t target, bool restore) noexcept {
    const auto current = ReadBoardSelection(mode, first_person);
    if (!owner.CanRefreshMount(target) || !current || !current->SameOwner(owner) || current->vehicle != target)
        return false;
    const char on_foot = static_cast<char>(0xff), seat = static_cast<char>(target >> 56);
    // A fault or a declined selector may leave our temporary byte. Restore only on the same module and set.
    if (restore) return current->set == owner.set && CompareClassification(current->module, seat, on_foot);
    if (!current->CanRefreshMount(target) && !current->MountApplied(target)) return false;
    return CompareClassification(current->module, on_foot, seat);
}

bool IsBoardMountQueue(const void* place) noexcept {
    constexpr std::array<std::uint8_t, 42> kCall{
        0x48, 0x8B, 0x0D, 0x4C, 0x3A, 0x2A, 0x05, 0x41, 0xB9, 0x08, 0x00, 0x00, 0x00,
        0x44, 0x88, 0x64, 0x24, 0x28, 0x48, 0x89, 0x74, 0x24, 0x20, 0xE8, 0xAF, 0x68, 0xE8, 0xFF,
        0x48, 0x8B, 0x87, 0x90, 0x01, 0x00, 0x00, 0x83, 0xB8, 0xA0, 0x02, 0x00, 0x00, 0x03};
    constexpr std::array<std::uint8_t, 29> kSelect{
        0x48, 0x8B, 0x8B, 0x70, 0x07, 0x00, 0x00, 0x48, 0x8D, 0x94, 0x24, 0xE8, 0x00, 0x00, 0x00,
        0x44, 0x88, 0xA4, 0x24, 0xE8, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x01, 0xFF, 0x50, 0x30};
    const auto* base = static_cast<const void*>(GetModuleHandleW(nullptr));
    std::array<std::uint8_t, kCall.size()> call{};
    std::array<std::uint8_t, kSelect.size()> select{};
    return base && reinterpret_cast<std::uintptr_t>(place) == reinterpret_cast<std::uintptr_t>(base) + 0xE21880 &&
           Read(base, 0xF9AFB5, call) && call == kCall && Read(base, 0xF2D07F, select) && select == kSelect;
}

bool BoardMountClip(std::uint32_t clip, std::uint32_t kind, std::uint32_t flags, bool delayed) noexcept {
    if (flags != 8 || delayed) return false;
    if (kind == 1)
        return clip == 0x53758BED || clip == 0x01DB16B4 || clip == 0x3DFD6EFC || clip == 0x6F53F3A5 || clip == 0x75B4F600 ||
               clip == 0x3897A3D5;
    if (kind == 2)
        return clip == 0x11A19E23 || clip == 0x4665CE53 || clip == 0x7A43B61B || clip == 0x5A9F4628 || clip == 0x0D5B1658 ||
               clip == 0x317D6E10;
    return kind == 3 && (clip == 0x36BBB2D8 || clip == 0x0A9DCA90 || clip == 0x5D599AE0 || clip == 0x1AC30DFF);
}

bool IsTruckExitQueue() noexcept {
    constexpr std::array<std::uint8_t, 25> kCall{0x48, 0x8B, 0x0D, 0x51, 0x69, 0x2A, 0x05, 0xE8, 0xC4, 0x97, 0xE8, 0xFF, 0x89,
                                                 0xBB, 0xAC, 0x01, 0x00, 0x00, 0xC6, 0x83, 0xA0, 0x01, 0x00, 0x00, 0x01};
    constexpr std::array<std::uint8_t, 28> kJump{0x24, 0xFD, 0x0C, 0x14, 0x88, 0x81, 0x80, 0x11, 0x00, 0x00, 0x48, 0x8B, 0x0D, 0xAA,
                                                 0x82, 0x2A, 0x05, 0xE8, 0x1D, 0xB1, 0xE8, 0xFF, 0xEB, 0x0E, 0xC5, 0xE8, 0x57, 0xD2};
    std::array<std::uint8_t, kCall.size()> call{};
    std::array<std::uint8_t, kJump.size()> jump{};
    const auto* base = static_cast<const void*>(GetModuleHandleW(nullptr));
    return Read(base, 0xF980B0, call) && call == kCall && Read(base, 0xF9674D, jump) && jump == kJump;
}

bool TruckExitClip(std::uint32_t clip, std::uint32_t flags, bool delayed) noexcept {
    return flags == 0x18 && !delayed && (clip == 0x7ED53E29 || clip == 0x571091AB || clip == 0x42F34661 || clip == 0x6B36E9E3 ||
                                         clip == 0x15371611 || clip == 0x3271156A || clip == 0x0E576D22 || clip == 0x59933D52 ||
                                         JumpOffClip(clip));
}

// By the way onto it (from below, from above, from the side) and by its length, and the heavy gun by a setting of the game's.
static bool LadderScene(std::uint32_t clip) noexcept {
    return clip == 0x27DA40CE || clip == 0x519B4837 || clip == 0x0AFE889E || clip == 0x52176EC1 || clip == 0x24566638 || clip == 0x7F33A691;
}
static bool HeavyGunScene(std::uint32_t clip) noexcept { return clip == 0x593AA92A || clip == 0x1E600AD0; }

bool AreFootSceneQueues() noexcept {
    constexpr std::array<std::uint8_t, 30> kLadder{0x48, 0x8B, 0x0D, 0x41, 0xE9, 0x13, 0x05, 0x41, 0xB9, 0x0C, 0x00, 0x01, 0x00, 0x44, 0x88,
                                                   0x7C, 0x24, 0x28, 0x8B, 0xD7, 0x4C, 0x89, 0x7C, 0x24, 0x20, 0xE8, 0xA2, 0x17, 0xD2, 0xFF};
    constexpr std::array<std::uint8_t, 26> kGun{0x89, 0x93, 0xA0, 0x01, 0x00, 0x00, 0x45, 0x33, 0xC9, 0x48, 0x8B, 0x0D, 0xC0,
                                                0x70, 0x14, 0x05, 0x48, 0x89, 0x7C, 0x24, 0x20, 0xE8, 0x2E, 0x9F, 0xD2, 0xFF};
    std::array<std::uint8_t, kLadder.size()> ladder{};
    std::array<std::uint8_t, kGun.size()> gun{};
    const auto* base = static_cast<const void*>(GetModuleHandleW(nullptr));
    return Read(base, 0x11000C0, ladder) && ladder == kLadder && Read(base, 0x10F7938, gun) && gun == kGun;
}

bool FootScene(std::uint32_t clip, std::uint32_t flags, const void* vehicle, bool delayed) noexcept {
    return !vehicle && !delayed && ((flags == 0x1000C && LadderScene(clip)) || (!flags && HeavyGunScene(clip)));
}

bool IsFootSceneCaller(std::uintptr_t base, std::span<void* const> stack, std::uint32_t clip) noexcept {
    return IsNearestGameCaller(base, stack, LadderScene(clip) ? 0x11000DE : 0x10F7952);
}
bool FootSceneCaller(std::uint32_t clip) noexcept { return BoardCameraCaller(LadderScene(clip) ? 0x11000DE : 0x10F7952); }

bool BoardMountQueueAllowed() noexcept {
    const auto* base = static_cast<const void*>(GetModuleHandleW(nullptr));
    const void* scene = nullptr;
    std::uint64_t flags = 0;
    // The queue writer checks these native scene masks before accepting an immediate clip.
    return Read(base, 0x623E4C0, scene) && Read(scene, 0x160, flags) &&
           !(flags & ((1u << 6) | (1u << 14) | (1u << 20)));
}

bool MatchBoardMountQueue(const void* service, const void* vehicle, std::uint64_t target) noexcept {
    std::uint64_t native_target = 0;
    // Leave unverified vehicle references native.
    return SeatSet(target) && Read(vehicle, 0x320, native_target) && native_target == target &&
           !CameraSceneWaits(CameraQueueMarks(service));
}

// The cut-in module takes the marks at +1E, +1F, +20, +21 and +23 each frame, and the camera of another mode the one at +22.
std::uint64_t CameraQueueMarks(const void* service) noexcept {
    std::array<std::uint8_t, 6> marks{};
    if (!Read(service, 0x1E, marks)) return ~std::uint64_t{0};
    std::uint64_t packed = 0;
    std::memcpy(&packed, marks.data(), marks.size());
    return packed;
}


bool CameraSceneWaits(std::uint64_t marks) noexcept { return (marks & 0xFFFF'FF00'FF00'00FF) != 0; }

std::optional<BoardEntryView> ReadBoardEntryView(const void* mode, std::uintptr_t first_person, const void* player) noexcept {
    BoardEntryView view{};
    const void *owner = nullptr, *controller = nullptr, *parameters = nullptr, *pending = nullptr;
    std::uintptr_t table = 0, player_table = 0;
    std::uint64_t vehicle = 0;
    std::uint8_t alternate = 0, locked = 0, classification = 0;
    const auto entity = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x3233158;
    if (!player || !Read(mode, 0x38, owner) || owner != player || !Read(owner, 0, player_table) || player_table != entity ||
        !Read(mode, kActiveModule, view.module) || !Read(view.module, 0, table) || !Read(view.module, 0x10, view.kind) ||
        !Read(owner, 0x5658, controller) || !Read(controller, 0x7548, view.action) ||
        !Read(owner, 0x56C8, parameters) || !Read(parameters, 0x5D0, view.flags) ||
        !Read(parameters, 0xC68, vehicle) || !Read(mode, kParameterSet, view.set) || !Read(mode, 0x79C, view.request) ||
        !Read(mode, 0x7E6, view.priority) || !Read(mode, 0x778, pending) ||
        !Read(mode, 0x2D50, alternate) || !Read(mode, 0x210B, locked)) return {};
    if (first_person && table == first_person) {
        if (!Read(view.module, 0x8C, classification)) return {};
        view.classification = classification;
    }
    if (vehicle != UINT64_MAX) view.vehicle_type = static_cast<std::uint8_t>(vehicle >> 56);
    view.own = PlayersOwnView(mode);
    view.module_player = PlayerOf(mode) == owner;
    view.pending = pending != nullptr;
    view.alternate = alternate != 0;
    view.parameter_locked = locked != 0;
    return view;
}

ActionFlags* VehicleExitFlags(const void* state, const void* player) noexcept {
    // Only during the driver's own RideAndGetOff (168), including its release edge.
    constexpr std::uint32_t kDismount = 1u << 8, kDriving = 1u << 31;
    const void *controller = nullptr, *owner = nullptr, *holder = nullptr, *parameters = nullptr, *expected = nullptr;
    std::uint32_t action = 0, flags = 0, held = 0, released = 0, locked = 0;
    if (!player || !Read(state, 0xA0, controller) || !controller || !Read(player, 0x5658, owner) || owner != controller ||
        !Read(controller, 0x288, held) || !Read(controller, 0x2E8, released) || !((held | released) & kDismount) ||
        !Read(controller, 0x730C, locked) || (locked & kDismount) || !Read(controller, 0x7548, action) || action != 14 ||
        !Read(state, 0x90, holder) || !Read(holder, 0x2A8, parameters) || !Read(player, 0x56C8, expected) ||
        parameters != expected || !Read(parameters, 0x5D0, flags) || !(flags & kDriving) || !(flags & kLookingAround)) return nullptr;
    return reinterpret_cast<ActionFlags*>(reinterpret_cast<std::uintptr_t>(parameters) + 0x5D0);
}

LookingAroundAside::LookingAroundAside(ActionFlags* flags) noexcept
    : flags_(flags && (InterlockedAnd(flags, ~kLookingAround) & kLookingAround) ? flags : nullptr) {}

LookingAroundAside::~LookingAroundAside() {
    if (flags_) InterlockedOr(flags_, kLookingAround);
}

}  // namespace decima
