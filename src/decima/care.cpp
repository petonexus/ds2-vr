#include "decima/care.h"

#include <windows.h>

#include <intrin.h>

#include <array>
#include <cmath>
#include <cstring>

#include "decima/camera_look.h"
#include "decima/hand_cargo.h"
#include "decima/hand_state.h"
#include "decima/memory.h"
#include "decima/ride_offer.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr std::size_t kPlayerPad = 0x56E0, kPlayerController = 0x5658, kPlayerEquipment = 0x5718, kAction = 0x7548;
constexpr unsigned kCare = 7, kWalk = 1;       // EDSPlayerActionStateExported
constexpr unsigned kFunction = 253;            // EDSFunction HUD_AmmoSelector: the D-pad down
constexpr unsigned kWords = 0x5A;              // the words of the offer
constexpr std::size_t kChosen = 0x25140 + kFunction * 0xD8;  // what the pad has chosen for the button
constexpr std::size_t kUpdating = 0x2510E;
constexpr std::size_t kPace = 0x1134, kConfig = 0xD58, kLeast = 0x200, kMost = 0x204;  // PlayerConfigData, BBDandlingPressure
constexpr std::size_t kCounts = 0xD60;                                                 // a byte: the pace is measured now
constexpr std::size_t kStickAhead = 0x3188, kStickLocked = 0x7358;                     // of the controller, bit 0 of the second
// Of the action's plugin, which stands in the controller's list, and of the state behind it.
constexpr std::size_t kActions = 0x73A0, kCarePlugin = 0xC8, kPluginActive = 8, kPluginEnds = 0xA, kPluginController = 0x28;
constexpr std::size_t kPhase = 0x118, kPhaseWanted = 0x11A, kPluginState = 0x140;
constexpr std::size_t kStatePlugin = 0x10, kStage = 0x58, kLooked = 0x5C, kInRoom = 0xE1;
constexpr std::size_t kPlayerParameters = 0x56C8, kActionFlags = 0x5D0;
constexpr std::uint32_t kSubjectCamera = 4;
constexpr std::uint8_t kLooks = 1, kHolds = 2;
// Of the camera.
constexpr std::size_t kModuleMode = 8, kModulePlayer = 0x18, kSetRequest = 0x79C;
constexpr std::uint16_t kNoRequest = 299, kShowPod = 184;
constexpr std::size_t kTurnFlags = 0xDB0, kTurnAskedId = 0xE7C, kTurning = 0xB84, kTurningId = 0xB88;
constexpr std::uint32_t kTurnAsked = 8, kTurnId = 0x2040BD48, kNoId = 0xFFFFFFFF;

Address Part(Address player, std::size_t offset, Address table) noexcept {
    Address part = 0, found = 0;
    return player && ReadMemory(player + offset, part) && part && ReadMemory(part, found) && found == table ? part : 0;
}

// As 0xF66A60 decides it: a pad without a motion sensor, a keyboard, or the player's own choice.
bool ByStick(const CareTables& tables) noexcept {
    std::int32_t kind = 0;
    std::uint8_t other = 0, choice = 0;
    Address options = 0, controls = 0;
    if (!ReadMemory(tables.pad_kind, kind) || !ReadMemory(tables.other_input, other)) return false;
    if (kind != 0 && kind != 1 && kind != 4 && kind != 5) return true;
    return other || (ReadMemory(tables.options, options) && options && ReadMemory(options + 0xA0, controls) && controls &&
                     ReadMemory(controls + 0xE, choice) && choice == 1);
}

}  // namespace

bool IsCareOffer(const void* match) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<Address>(match) == base + 0xE36D10;
}

std::optional<CareTables> ResolveCareTables() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto hands = ResolveHandTables();
    const auto cargo = ResolveCargoTables();
    constexpr std::array<std::uint8_t, 16> kChoice{0x8B, 0x05, 0x96, 0xF5, 0x2D, 0x05, 0xFF, 0xC0, 0x83, 0xF8, 0x07, 0x77, 0x35, 0x48, 0x8D, 0x15};
    std::array<std::uint8_t, 16> code{};
    if (!hands || !cargo || !IsPrimaryTable(base + 0x3259EA0, base + 0x435ECE0, 0x14C0) || !ReadMemory(base + 0xF66A60, code) ||
        code != kChoice) return {};
    // The plugin's own start and end, and what it runs in its two phases.
    const auto plugin = base + 0x325CE80;
    std::array<Address, 7> slots{};
    std::array<Address, 3> phases{};
    if (!ReadMemory(plugin, slots) || slots[1] != base + 0xFB72A0 || slots[6] != base + 0xFB7380 ||
        !ReadMemory(base + 0x2E0BB90, phases) || phases[kLooks] != base + 0xFB7430 || phases[kHolds] != base + 0xFB7DA0) return {};
    return CareTables{cargo->pad_operator, hands->controller, base + 0x3259EA0, base + 0x6245FFC, base + 0x623DE36, base + 0x6281F68,
                      hands->parameters, plugin, base + 0x41EF360, base + 0x44826A0, base + 0x4485C70};
}

std::optional<CareState> ReadCare(Address player, const CareTables& tables) noexcept {
    const auto pad = Part(player, kPlayerPad, tables.pad), controller = Part(player, kPlayerController, tables.controller);
    CareState care;
    if (!pad || !controller || !ReadMemory(controller + kAction, care.action)) return {};
    care.active = care.action == kCare;
    care.stick = ByStick(tables);

    std::array<std::byte, 0x20> chosen{};
    std::uint8_t updating = 0, page = 0, disabled = 0;
    unsigned function = 0;
    if (ReadMemory(pad + kUpdating, updating) && !updating && ReadMemory(pad + kChosen, chosen)) {
        std::memcpy(&page, chosen.data() + 1, sizeof page);
        std::memcpy(&function, chosen.data() + 4, sizeof function);
        std::memcpy(&care.words, chosen.data() + 8, sizeof care.words);
        std::memcpy(&disabled, chosen.data() + 0x16, sizeof disabled);
        care.disabled = disabled;
        care.listed = function == kFunction && ButtonListed(controller, kFunction, page);
        care.offered = care.action == kWalk && care.listed && care.words == kWords && !disabled &&
                       ReadMemory(pad + kUpdating, updating) && !updating;
    }

    float ahead = 0;
    std::uint32_t locked = 0;
    if (ReadMemory(controller + kStickAhead, ahead) && std::isfinite(ahead)) care.ahead = ahead;
    care.locked = ReadMemory(controller + kStickLocked, locked) && (locked & 1);

    Address config = 0;
    float pace = 0;
    std::uint8_t counts = 0;
    std::array<float, 2> limits{};
    static_assert(kMost == kLeast + sizeof(float));
    const auto equipment = Part(player, kPlayerEquipment, tables.equipment);
    care.counts = equipment && ReadMemory(equipment + kCounts, counts) && counts;
    if (equipment && ReadMemory(equipment + kPace, pace) && std::isfinite(pace) && ReadMemory(equipment + kConfig, config) && config &&
        ReadMemory(config + kLeast, limits) && limits[0] > 0 && limits[1] > limits[0] && limits[1] < 1000)
        care.pace = pace, care.least = limits[0], care.most = limits[1];
    return care;
}

std::optional<CareRun> RunningCare(Address player, const CareTables& tables) noexcept {
    const auto controller = Part(player, kPlayerController, tables.controller);
    unsigned action = 0;
    Address actions = 0, back = 0, state = 0;
    if (!controller || !ReadMemory(controller + kAction, action) || action != kCare ||
        !ReadMemory(controller + kActions, actions)) return {};
    CareRun run;
    std::uint8_t active = 0, phase = 0, wanted = 0, stage = 0, room = 0;
    run.plugin = Part(actions, kCarePlugin, tables.plugin);
    if (!run.plugin || !ReadMemory(run.plugin + kPluginController, back) || back != controller ||
        !ReadMemory(run.plugin + kPluginActive, active) || !active || !ReadMemory(run.plugin + kPhase, phase) ||
        !ReadMemory(run.plugin + kPhaseWanted, wanted) || !ReadMemory(run.plugin + kPluginState, state) || !state ||
        !ReadMemory(state + kStatePlugin, back) || back != run.plugin || !ReadMemory(state + kStage, stage) ||
        !ReadMemory(state + kLooked, run.looked) || !ReadMemory(state + kInRoom, room)) return {};
    run.phase = phase, run.wanted = wanted, run.stage = stage, run.room = room;
    return run;
}

bool TakeThePod(Address player, const CareTables& tables) noexcept {
    const auto run = RunningCare(player, tables);
    const auto parameters = Part(player, kPlayerParameters, tables.parameters);
    std::uint32_t flags = 0;
    if (!run || run->room || run->phase != kLooks || !(run->looked > 0) || !parameters ||
        !ReadMemory(parameters + kActionFlags, flags) || !(flags & kSubjectCamera)) return false;
    // As at 0xFB7745: the wish and the byte after it in one write. An end that the game asks for in the same moment stays.
    return _InterlockedCompareExchange16(reinterpret_cast<volatile short*>(run->plugin + kPhaseWanted), kHolds, kLooks) == kLooks;
}

bool EndCare(Address player, const CareTables& tables) noexcept {
    const auto run = RunningCare(player, tables);
    constexpr unsigned kPutsBack = 4;  // from this stage on it ends by itself, within ten seconds
    if (!run || (run->phase != kLooks && (run->phase != kHolds || run->stage >= kPutsBack))) return false;
    *reinterpret_cast<volatile std::uint8_t*>(run->plugin + kPluginEnds) = 1;  // as 0xF4D290 does
    return true;
}

bool KeepWalkingSet(void* module) noexcept {
    const auto at = reinterpret_cast<Address>(module);
    Address mode = 0;
    const void* player = nullptr;
    std::uint16_t asked = 0;
    if (!at || !ReadMemory(at + kModuleMode, mode) || !mode || !ReadMemory(mode + kSetRequest, asked) ||
        asked != kShowPod || !ReadMemory(at + kModulePlayer, player) ||
        CameraActionOf(player) != CameraAction::Care) return false;
    *reinterpret_cast<volatile std::uint16_t*>(mode + kSetRequest) = kNoRequest;
    return true;
}

bool ForgetCareTurn(void* mode, const void* player, bool just_over) noexcept {
    // A vehicle turns it under the same id.
    const auto action = CameraActionOf(player);
    const bool care = action == CameraAction::Care;
    if (!care && !(just_over && action == CameraAction::Basic)) return false;
    const auto at = reinterpret_cast<Address>(mode);
    std::uint32_t flags = 0, asked = 0, turning = 0;
    std::uint8_t runs = 0;
    if (!at || !ReadMemory(at + kTurnFlags, flags) || !ReadMemory(at + kTurnAskedId, asked) || !ReadMemory(at + kTurning, runs) ||
        !ReadMemory(at + kTurningId, turning)) return false;
    const bool wants = (flags & kTurnAsked) && asked == kTurnId;
    // One that runs loses its id when the action's own limits stop the camera (0xF224B9).
    const bool goes = runs && (turning == kTurnId || (care && turning == kNoId));
    if (!wants && !goes) return false;
    if (wants) *reinterpret_cast<volatile std::uint32_t*>(at + kTurnFlags) = flags & ~kTurnAsked;
    if (goes) *reinterpret_cast<volatile std::uint8_t*>(at + kTurning) = 0;
    return true;
}

}  // namespace decima
