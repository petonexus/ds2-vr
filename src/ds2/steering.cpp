#include "ds2/steering.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <mutex>
#include <string>

#include "decima/camera_look.h"
#include "decima/clung.h"
#include "decima/gun_sights.h"
#include "decima/hand_state.h"
#include "decima/menu.h"
#include "decima/near_camera.h"
#include "decima/player_run.h"
#include "decima/rope_release.h"
#include "decima/truck_cabin.h"
#include "ds2/arm_pace.h"
#include "ds2/blow_gate.h"
#include "ds2/board_entry.h"
#include "ds2/board_return.h"
#include "ds2/body_lift.h"
#include "ds2/care_action.h"
#include "ds2/eyes.h"
#include "ds2/far_mark.h"
#include "ds2/feet_height.h"
#include "ds2/find.h"
#include "ds2/fist_contact.h"
#include "ds2/foot_eyes.h"
#include "ds2/gun_aim.h"
#include "ds2/scope_gate.h"
#include "ds2/ladder_hands.h"
#include "ds2/ladder_lean.h"
#include "ds2/board_turbo.h"
#include "ds2/near_people.h"
#include "ds2/player_fit.h"
#include "ds2/qpc.h"
#include "ds2/ride_pickup.h"
#include "ds2/room_view.h"
#include "ds2/shoulder_sensor.h"
#include "ds2/steady_camera.h"
#include "ds2/view_probe.h"
#include "xr/session.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kLastsMs = 100;
constexpr std::uint64_t kBoardReturnMs = 1400;
std::uintptr_t g_first_person = 0;
std::atomic<std::uint64_t> g_steered_at = 0;
constexpr unsigned kCameraActionBits = 4;
constexpr std::uint64_t kCameraActionMask = (1 << kCameraActionBits) - 1;
static_assert(static_cast<std::uint64_t>(decima::CameraAction::StepOn) <= kCameraActionMask);
std::atomic<std::uint64_t> g_foot_view = 0;  // sampled after the native camera update: tick above, action below
std::atomic<BoardVisit> g_board{};
std::atomic<std::uint64_t> g_wheeled_view = 0;  // camera set in the low byte, sample tick above
std::atomic<std::uint64_t> g_room_epoch = 0;  // a new tracking origin can keep the same camera lease
std::atomic<const void*> g_player = nullptr;
std::mutex g_base_lock;
LookBase g_base;  // what the last board ride left under the direction of the walking camera
std::atomic<float> g_written = std::numeric_limits<float>::quiet_NaN();  // the heading given to the last camera update
std::atomic<float> g_held = std::numeric_limits<float>::quiet_NaN();  // the heading of the walking camera after its update
std::atomic<float> g_ride_base = std::numeric_limits<float>::quiet_NaN();  // the yaw that a ride left under it, for the report
std::atomic<CameraUse> g_camera_use = CameraUse::Player;
std::atomic<RestHeadSeen> g_rest_head{};
const void *g_rest_menu = nullptr, *g_rest_menu_update = nullptr;
std::atomic<BoardCameraReturn> g_board_return{};
std::atomic<decima::ActionFlags*> g_flags = nullptr;  // of the player whose camera is steered
std::atomic<bool> g_fighting_hooked = false;
std::atomic<const SteadyCamera*> g_followed = nullptr;  // the one of the main view, which stays as long as the mod
std::atomic<FightingReport> g_fighting{};
std::atomic<std::uint64_t> g_fighting_count = 0;

// Another camera clears it at once. With 100 ms a slow frame of his ride (S015, 39:12 of the voice) took the seat, the
// body and the motorcycle away for a frame.
unsigned WheeledCamera() {
    const auto view = g_wheeled_view.load();
    return view && GetTickCount64() - (view >> 8) <= kRideLastsMs ? static_cast<unsigned>(view & 255) : 0;
}

// The gates that a piece beside a ride goes through: the look at the pieces, and two of a hand, while that hand tries to take one.
constexpr int kActionBlockedSite = 0, kHandMayPickUpSite = 2, kNaturalPickupSite = 16;
bool AsksForRidePickup(int site) {
    return site == kNaturalPickupSite || ((site == kActionBlockedSite || site == kHandMayPickUpSite) && g_hand_tries);
}

// One gate of the game, asked with the flag down when it asks for the steered player. Site only tells the hooks apart.
template <int Site, decima::ActionFlags* (*FlagsOf)(const void*) noexcept, typename R, typename... A>
R OnGate(live::Original<R(void*, A...)>& original, void* self, A... rest) {
    auto* flags = g_flags.load();
    if (!flags || FlagsOf(self) != flags)
        flags = AsksForRidePickup(Site) && WantedLook(GetTickCount64()) ? RidePickupFlags(FlagsOf(self)) : nullptr;
    const decima::LookingAroundAside aside(flags);
    return original(self, rest...);
}

// A surrounding OnGate can already have lowered the camera flag. Decline the local strike explicitly in that case too.
template <int Site, decima::ActionFlags* (*FlagsOf)(const void*) noexcept>
bool OnBlowGate(live::Original<bool(void*)>& original, void* self) {
    auto* flags = g_flags.load();
    if (!flags || FlagsOf(self) != flags) return original(self);
    if (!ButtonStrikes(GetTickCount64())) return false;
    const decima::LookingAroundAside aside(flags);
    return original(self);
}

// And for what a state or the plugin offers on the button. That is always asked, for one of the offers is to break free.
template <int Site, decima::ActionFlags* (*FlagsOf)(const void*) noexcept, bool Frees>
bool OnBlowOffer(live::Original<bool(void*, int, void*)>& original, void* self, int function, void* prompt) {
    auto* flags = g_flags.load();
    const bool his = flags && FlagsOf(self) == flags;
    const decima::LookingAroundAside aside(his ? flags : nullptr);
    const bool offered = original(self, function, prompt);
    return his ? OffersBlow(offered, function, Frees, GetTickCount64()) : offered;
}

bool OnFightingTry(live::Original<decima::FightingTryStart>& original, void* plugin) {
    const auto* player = PlayerEntity();
    auto* flags = g_flags.load();
    const bool local = flags && decima::FlagsOfAction(plugin) == flags;
    // The try-start itself can choose the combo even without a prompt. A previous offer cannot authorize it.
    const bool hunters = local && decima::Clung(player), creature = local && decima::ShakeOffHeld(player, plugin);
    const auto permission = local ? TryBlow(GetTickCount64(), hunters || creature) : BlowPermission::Any;
    if (permission == BlowPermission::Block) return false;
    const decima::LookingAroundAside aside(local ? flags : nullptr);
    const bool chosen = AskForBlow(local ? player : nullptr, [&] { return original(plugin); });
    const auto move = chosen && local ? decima::FightingMove(plugin) : std::nullopt;
    const bool filtered = permission == BlowPermission::Escape &&
        (!move || !decima::EscapeMove(*move, hunters && decima::Clung(player), creature && decima::ShakeOffHeld(player, plugin)));
    if (hunters || creature) NoteEscapeChoice(permission, chosen, move, filtered);
    if (filtered) return false;
    const auto now = GetTickCount64();
    if (move && player && player == PlayerEntity() && flags == g_flags && !AnotherCamera() && Steered(now))
        g_fighting.store({player, ++g_fighting_count, now, *move});
    return chosen;
}

// A gate that is not where this build has it stays as the game has it, and the log names it.
template <auto Detour>
bool HookAt(const live::Host& host, const decima::Signature& signature) {
    auto* place = Find(host, signature);
    if (place && live::Hook<Detour>::Set(host, place)) return true;
    const auto line = "steering: first person goes on shutting out what this lets through: " + std::string(signature.name);
    host.log(line.c_str());
    return false;
}

// "Not ready" at the one automatic call sets the game's own count of still seconds back to zero. A rest that was asked for goes on.
bool OnRestReady(live::Original<decima::RestReady>& original, const void* readiness, bool allow_shelter) {
    if (!original(readiness, allow_shelter)) return false;
    const auto head = g_rest_head.load();
    const auto now = GetTickCount64();
    if (!allow_shelter || !head.Speaks(RestPlayer(now), now)) return true;
    const DWORD error = GetLastError();
    const bool there = decima::OwnAutomaticRest(readiness, head.player) && decima::AutomaticRestCaller() &&
                       decima::ExplorationMenuClear(g_rest_menu, g_rest_menu_update) == true;
    SetLastError(error);
    return !there;
}

// On a vehicle the game owns the heading. The live head still has to belong to the player's own view.
// Leave speed, clearance and the actual state transition to the original check.
bool OnVehicleExit(live::Original<bool(void*)>& original, void* state) {
    const auto* player = AnotherCamera() ? nullptr : PlayerEntity();
    if (player) {
        ObserveRide(state, player);
        NoteBoardTurbo(state, player, GetTickCount64());
    }
    auto* flags = decima::VehicleExitFlags(state, player);
    const auto now = GetTickCount64();
    const bool eligible = flags && !RideMarkOwnsExit(player, now) && WantedLook(now);
    bool allowed;
    {
        const decima::LookingAroundAside aside(eligible ? flags : nullptr);
        allowed = original(state);
    }
    if (eligible && allowed) {
        const DWORD error = GetLastError();
        NoteNativeBoardExit(player, g_room_epoch.load(std::memory_order_relaxed), GetTickCount64());
        SetLastError(error);
    }
    return allowed;
}

// The native ground resolver treats first person as looking around and skips its movement input.
void OnGroundRopeUpdate(live::Original<decima::GroundRopeUpdate>& original, void* state, float seconds) {
    decima::ActionFlags* flags = nullptr;
    if (!AnotherCamera() && WantedLook(GetTickCount64())) {
        static const auto tables = decima::ResolveRopeTables();
        if (tables) flags = decima::GroundRopeWalkFlags(state, PlayerEntity(), *tables);
    }
    const decima::LookingAroundAside aside(flags);
    original(state, seconds);
}

// From inside the head the game's camera can turn the stick upside down on a rope, as when he looks at his hands.
bool OnRopeUp(live::Original<bool(void*)>& original, void* state) {
    const bool up = original(state);
    if (AnotherCamera() || !WantedLook(GetTickCount64())) return up;
    static const auto tables = decima::ResolveRopeTables();
    static decima::RopeWay way;
    return tables ? way.Up(decima::ReadRopeStick(state, PlayerEntity(), *tables), up, GetTickCount64()) : up;
}

void FollowBoardReturn(const void* mode, const void* player, bool own, decima::BoardView board, std::uint64_t now) {
    auto previous = g_board_return.load();
    if (!previous.exit && board != decima::BoardView::OnFoot) return;
    auto next = previous;
    if (board == decima::BoardView::OnFoot && player) {
        if (!previous.exit || previous.player != player || previous.returned) next = {player, now, 0};
    } else if (now < previous.exit || now - previous.exit > kBoardReturnMs || (player && previous.player != player)) {
        next = {};
    } else if (own && player && decima::ReadLook(mode, g_first_person)) {
        if (!next.returned) next.returned = now;
    } else if (previous.returned || board == decima::BoardView::Riding) {
        next = {};
    }
    if (next.exit != previous.exit || next.returned != previous.returned || next.player != previous.player)
        g_board_return.compare_exchange_strong(previous, next);
}

void OnCameraMode(live::Original<decima::CameraModeUpdate>& original, void* mode, float seconds) {
    const auto now = GetTickCount64();
    const bool room = RoomShown().has_value();
    const auto look = WantedLook(now);
    const bool board_entry = look && BoardEntryOwnsSteering(mode, now);
    if (look && !board_entry && decima::ReadLook(mode, g_first_person, room)) {
        // The lock ends before the game's memory is touched: a fault there can skip destructors.
        const float base = [] { const std::lock_guard lock(g_base_lock); return g_base.base(); }();
        const float heading = std::remainder(look->heading - base, 6.2831853f);
        decima::WriteLook(mode, {look->pitch, heading});
        g_written = heading;
        g_steered_at = now;
    } else {
        g_written = std::numeric_limits<float>::quiet_NaN();
        if (look && decima::ReadLookOutside(mode)) {  // he moves to where he looks there as well
            decima::WriteLookOutside(mode, *look);
            g_steered_at = now;
        }
    }
    if (look || ControlsAvailable()) BeforeCareCamera(mode, decima::PlayerOf(mode));
    const auto update = RunBoardSelection(original, mode, seconds, g_room_epoch, now, board_entry ? std::nullopt : look);
    if (update.steered) {
        g_steered_at = now;
        const std::lock_guard lock(g_base_lock);
        g_base.Arm();
    }
    const auto* player = decima::PlayerOf(mode);
    const bool own = decima::PlayersOwnView(mode, room);
    const auto board = own ? decima::BoardViewOf(mode, g_first_person, player) : decima::BoardView::Other;
    const auto seat = own ? decima::WheeledViewOf(mode, g_first_person, player) : 0;
    const auto wheeled = look ? seat : 0;
    FollowBoardReturn(mode, player, own, board, now);
    auto ride = g_board.load();
    const auto* rider = board == decima::BoardView::Riding ? player : nullptr;
    if (rider || ride.player) {
        ride.Observe(rider, now);
        g_board.store(ride);
        if (rider) NoteBoardRide(mode, rider, ride.number, now);
    }
    static BoardVisit cab;  // on wheels, of the camera's own thread; its numbers stay apart from those of the board
    cab.Observe(wheeled == 181 || wheeled == 182 ? player : nullptr, now);
    if (cab.player) NoteBoardRide(mode, player, cab.number | (std::uint64_t{1} << 32), now);
    if (rider || wheeled || room) {  // no walking camera, so no angle of the last ride is under this one
        const std::lock_guard lock(g_base_lock);
        g_base.Clear();
    }
    if (g_player.load() != player) g_wheeled_view = 0;
    g_player = player;
    g_wheeled_view = wheeled ? (now << 8) | static_cast<std::uint64_t>(wheeled) : 0;
    // The board exit can retain the narrow lens rule while the native interaction camera takes the screen.
    const bool returning = update.release || board == decima::BoardView::OnFoot;
    g_camera_use = own ? returning ? CameraUse::BoardTransition : CameraUse::Player :
                   decima::ReadLookOutside(mode) ? CameraUse::Outside : CameraUse::Native;
    const auto held = decima::ReadLook(mode, g_first_person, room);
    g_held = held ? held->heading : std::numeric_limits<float>::quiet_NaN();
    g_ride_base = decima::RideBaseHeading(mode).value_or(std::numeric_limits<float>::quiet_NaN());
    const bool walking_view = look && held;
    // A moment without tracking is still the player's own view.
    NoteSensorView(own && held && !room ? SensorView::OnFoot : rider || seat ? SensorView::Riding : SensorView::Other, player, now);
    const auto action = decima::CameraActionOf(player);
    // The care action belongs to the game's own first person, so nothing has to be let through while it runs.
    g_flags = walking_view && action != decima::CameraAction::Care ? decima::PlayerFlags(mode) : nullptr;
    g_foot_view = own && walking_view && !room && board == decima::BoardView::Other && !wheeled
        ? (now << kCameraActionBits) | static_cast<std::uint64_t>(action) : 0;
}

}  // namespace

void StartSteering(const live::Host& host, bool (*controls_available)()) {
    auto* place = Find(host, decima::kCameraModeUpdate);
    g_first_person = decima::FirstPersonModule(place);
    if (!g_first_person || !live::Hook<OnCameraMode>::Set(host, place)) {
        host.log("steering: the game's camera cannot be turned, so walking goes where the game looks");
        return;
    }
    StartBoardSelection(host, g_first_person, g_room_epoch, controls_available);
    HookAt<OnVehicleExit>(host, decima::kVehicleExit);
    if (decima::ResolveRopeTables()) {
        HookAt<OnGroundRopeUpdate>(host, decima::kGroundRopeUpdate);
        HookAt<OnRopeUp>(host, decima::kRopeUp);
    }
    g_rest_menu = host.place("DSUISplashScreenMenuFunction title UI load");
    g_rest_menu_update = host.place("DSUIRootMenuController update");
    auto* ready = Find(host, decima::kRestReady);
    if (!g_rest_menu || !g_rest_menu_update || !decima::IsRestReady(ready) || !live::Hook<OnRestReady>::Set(host, ready))
        host.log("automatic rest: native activity only");
    using decima::FlagsOfAction;
    HookAt<OnGate<kActionBlockedSite, FlagsOfAction, bool>>(host, decima::kActionBlocked);
    HookAt<OnGate<1, FlagsOfAction, bool>>(host, decima::kActionCanStart);
    HookAt<OnGate<kHandMayPickUpSite, decima::FlagsOfPickup, bool>>(host, decima::kHandMayPickUp);
    HookAt<OnGate<3, decima::FlagsOfCollect, bool>>(host, decima::kHandMayCollect);
    HookAt<OnGate<4, FlagsOfAction, bool>>(host, decima::kPickupBlocked);
    HookAt<OnGate<5, decima::FlagsOfPickupButton, void, int, void*>>(host, decima::kPickupButton);
    HookAt<OnGate<6, decima::FlagsOfBackpackState, bool, int>>(host, decima::kBackpackTakes);
    HookAt<OnGate<7, decima::FlagsOfBackpackState, bool, int, void*>>(host, decima::kBackpackStartsBy);
    HookAt<OnGate<8, decima::FlagsOfBackpackState, bool>>(host, decima::kBackpackStarts);
    // The sprint: the states of walking, asked with the flag down while the player sprints or asks to.
    using decima::FlagsOfSprintingState;
    HookAt<OnGate<9, FlagsOfSprintingState, void, float>>(host, decima::kIdleUpdate);
    HookAt<OnGate<10, FlagsOfSprintingState, void, float>>(host, decima::kMoveUpdate);
    HookAt<OnGate<11, FlagsOfSprintingState, void, float>>(host, decima::kDashUpdate);
    HookAt<OnGate<12, FlagsOfSprintingState, void, float>>(host, decima::kTurnUpdate);
    HookAt<OnGate<13, FlagsOfSprintingState, void, float>>(host, decima::kLittleMoveToIdleUpdate);
    HookAt<OnGate<14, FlagsOfSprintingState, void, float>>(host, decima::kAimUpdate);
    HookAt<OnGate<15, FlagsOfSprintingState, void, float>>(host, decima::kCrouchDashUpdate);
    HookAt<OnGate<kNaturalPickupSite, FlagsOfAction, bool, std::uintptr_t, void*, void*, float*, bool*>>(host, decima::kNaturalPickup);
    HookAt<OnGate<17, FlagsOfAction, int, int>>(host, decima::kUseLocationButton);
    // Fighting by hand: the functions that ask its gate, which is not hooked itself.
    using decima::FlagsOfFightingState, decima::FlagsOfGunState;
    g_fighting_hooked = HookAt<OnFightingTry>(host, decima::kFightingTryStart);
    constexpr bool kFrees = true;  // the button takes somebody's hands off him
    HookAt<OnBlowOffer<19, FlagsOfAction, !kFrees>>(host, decima::kFightingLook);
    HookAt<OnBlowOffer<20, FlagsOfFightingState, !kFrees>>(host, decima::kGloveChargeStartsBy);
    HookAt<OnBlowGate<21, FlagsOfFightingState>>(host, decima::kGloveChargeStarts);
    HookAt<OnBlowGate<22, FlagsOfFightingState>>(host, decima::kCounterShockStarts);
    HookAt<OnBlowOffer<23, FlagsOfFightingState, !kFrees>>(host, decima::kKickStartsBy);
    HookAt<OnBlowOffer<24, FlagsOfFightingState, kFrees>>(host, decima::kShakeOffStartsBy);
    HookAt<OnBlowOffer<25, FlagsOfFightingState, kFrees>>(host, decima::kSwingStartsBy);
    HookAt<OnBlowGate<26, FlagsOfGunState>>(host, decima::kAimedMayStrike);
    HookAt<OnBlowGate<27, FlagsOfGunState>>(host, decima::kReadyMayStrike);
}

void StopSteering() {
    g_fighting_hooked = false;
    g_fighting.store({});
    {
        const std::lock_guard lock(g_base_lock);
        g_base.Clear();
    }
    StopBoardSelection();
    g_room_epoch = 0;
    g_wheeled_view = 0;
    g_steered_at = 0;
    g_foot_view = 0;
    g_board.store({});
    g_flags = nullptr;
    g_player = nullptr;
    g_camera_use = CameraUse::Player;
    g_rest_head.store({});
    g_rest_menu = g_rest_menu_update = nullptr;
    CancelBoardReturn();
}

CameraUse CurrentCameraUse() { return g_camera_use; }

bool OutOfBody() { return CurrentCameraUse() == CameraUse::Outside; }

bool InHisHands(const void* menu_ui, const void* menu_update) {
    return OutOfBody() ? decima::ChoosesTheWayBack(menu_ui, menu_update)
                       : decima::ExplorationMenuClear(menu_ui, menu_update) == true;
}

bool CarriesScope() {
    const auto gun = AnotherCamera() ? std::nullopt : PlayersGunNow();
    return g_scope_gate.Carry(gun && decima::HasScope(gun->id));
}

CameraUse LensUse() {
    const auto use = CurrentCameraUse();
    return CarriesScope() && g_scope_gate.Allows(GetTickCount64()) ? CameraUse::Scope : use;
}

bool AnotherCamera() { return CurrentCameraUse() != CameraUse::Player; }

bool WalkersView() { return std::isfinite(g_held.load()) && !AnotherCamera(); }

std::optional<FightingReport> FightingRequests() {
    if (!g_fighting_hooked || AnotherCamera() || !PlayerEntity() || !Steered(GetTickCount64())) return {};
    const auto report = g_fighting.load();
    return report.player == PlayerEntity() ? report : FightingReport{};
}

static const void* WalkerIn(std::uint64_t now, bool (*fits)(decima::CameraAction), std::uint64_t within = kLastsMs) {
    const auto view = g_foot_view.load();
    const auto at = view >> kCameraActionBits;
    const auto action = static_cast<decima::CameraAction>(view & kCameraActionMask);
    if (!at || !fits(action) ||
        now < at || now - at > within || AnotherCamera() || g_board.load().player || WheeledCamera() ||
        GameEyes().Showing(now - at > kLastsMs ? at : now) != Drawn::Pair) return nullptr;
    return PlayerEntity();
}

const void* RestPlayer(std::uint64_t now) {
    return WalkerIn(now, [](decima::CameraAction action) { return action == decima::CameraAction::Basic; });
}
const void* RestPlayerLately(std::uint64_t now) { return WalkerIn(now, decima::KeepsWheel, core::kWheelWaitsMs); }
const void* FootPlayer(std::uint64_t now) {
    using enum decima::CameraAction;
    return WalkerIn(now, [](decima::CameraAction action) { return action == Basic || action == OnFeet || action == StepOn || action == Care || action == Ladder; });
}

void NoteRestHead(const void* player, std::uint64_t at) {
    g_rest_head.store({player, at});
}

void PublishRoomReference(std::uint64_t epoch) {
    g_room_epoch.store(epoch, std::memory_order_relaxed);
}

void RestHead::Observe(bool worn, const xr::StereoFrame& frame) {
    if (Fresh(worn, frame.view_serial)) NoteRestHead(RestPlayer(GetTickCount64()), frame.view_tick);
    else if (!worn) NoteRestHead(nullptr, 0);
}

BoardCameraReturn RecentBoardReturn(std::uint64_t now) {
    const auto state = g_board_return.load();
    return state.exit && now >= state.exit && now - state.exit <= kBoardReturnMs ? state : BoardCameraReturn{};
}

void CancelBoardReturn() {
    g_board_return.store({});
    CancelBoardSelection();
}

core::PictureHead BoardPictureHead(core::PictureHead head, bool stereo, const decima::ViewFrustum* frustum) {
    const auto returning = RecentBoardReturn(GetTickCount64());
    if (returning.exit && frustum && (!stereo || returning.returned)) {
        const auto vector = [](const std::array<float, 3>& axis) { return core::Vec3{axis[0], axis[1], axis[2]}; };
        head.board = {returning.exit, vector(frustum->axis_forward), vector(frustum->axis_up), frustum->position, stereo};
    }
    return head;
}

unsigned RideCamera() { return WheeledCamera(); }

bool RidingBoard(std::uintptr_t player) {
    const auto* owner = g_player.load();
    return player && player == reinterpret_cast<std::uintptr_t>(owner) && !AnotherCamera() &&
           g_board.load().Current(owner, GetTickCount64());
}

std::uint64_t CurrentBoardVisit() {
    const auto ride = g_board.load();
    return AnotherCamera() ? 0 : ride.Current(g_player.load(), GetTickCount64());
}

bool RidingWheeledVehicle(std::uintptr_t player) {
    return player && player == reinterpret_cast<std::uintptr_t>(g_player.load()) && WheeledCamera();
}

std::optional<decima::BodyFrame> PlayerBody() { return decima::ReadEntityFrame(g_player); }

bool Steered(std::uint64_t now) { return now - g_steered_at <= kLastsMs; }
bool SteeredLately(std::uint64_t now) {
    const std::uint64_t at = g_steered_at;
    return now <= at || now - at <= 1000;
}

// Tells the report where the player looks and goes, all from one frame.
static void NoteDirections(const decima::ViewFrustum& camera, const decima::ViewFrustum& view, const core::Pose& head,
                           CameraPosture posture, bool steered, std::uint64_t now, const std::optional<LocalCab>& cab) {
    static CameraPosture before = CameraPosture::Unspecified;
    const bool entered = posture != before;
    before = posture;
    const auto heading = [](float x, float y) { return std::atan2(-x, y); };
    if (posture == CameraPosture::Truck) {
        const auto ahead = cab ? cab->sample.truck.forward : core::Vec3{0, 1, 0};
        const float front = heading(ahead.x, ahead.y), turn = heading(view.axis_forward[0], view.axis_forward[1]) - front;
        std::optional<CabEyes> eyes;
        if (cab) {
            const float east = -std::sin(front), north = std::cos(front);
            const decima::BodyFrame level{view.position, {north, -east, 0}, {east, north, 0}, {0, 0, 1}};
            eyes = {cab->sample.truck.Point(view.position), level.Point(cab->sample.stick.position), std::asin(std::clamp(ahead.z, -1.f, 1.f))};
        }
        NoteCab(entered, eyes, turn);
        return;
    }
    const auto body = PlayerBody();
    // The care action keeps the game's camera near the way the body faces. That is no turn left under the head's.
    if (!body || AnotherCamera() || posture == CameraPosture::Rider || posture == CameraPosture::Care || posture == CameraPosture::Room) return;
    const float held = g_held, written = g_written, ride_base = g_ride_base;
    if (steered && std::isfinite(written)) {
        const std::lock_guard lock(g_base_lock);
        g_base.Follow(heading(camera.axis_forward[0], camera.axis_forward[1]), written);
    }
    const DirectionSample sample{now, body->position[0], body->position[1], LookOf(view, head).heading,
                                 heading(camera.axis_forward[0], camera.axis_forward[1]), heading(body->forward.x, body->forward.y),
                                 std::isfinite(held) ? std::optional(held) : std::nullopt, steered,
                                 std::isfinite(ride_base) ? std::optional(ride_base) : std::nullopt};
    if (posture == CameraPosture::Board) NoteBoardDirection(sample);
    else NoteWalkDirection(sample);
}

core::Fade::Shown InCabTurn(core::Fade::Shown shown) {
    const auto* steady = g_followed.load();
    if (steady && !shown.flat) shown.light *= steady->cab_light(QpcSeconds());
    return shown;
}

// From the player's action itself: the parameters of the walking camera need not be there on a ladder.
static bool OnLadder() {
    return !AnotherCamera() && !g_board.load().player && decima::CameraActionOf(PlayerEntity()) == decima::CameraAction::Ladder;
}

decima::ViewFrustum FollowLocalCamera(SteadyCamera& steady, const decima::ViewFrustum& camera, const core::Pose& head,
                                     float turned, std::uint64_t stream) {
    g_followed = &steady;
    const auto now = GetTickCount64();
    const bool steered = Steered(now);
    const auto foot_view = g_foot_view.load();
    const auto foot_at = foot_view >> kCameraActionBits;
    const auto wheeled = WheeledCamera();
    auto posture = CameraPosture::Unspecified;
    if (wheeled == 182) posture = CameraPosture::Truck;
    else if (wheeled) posture = CameraPosture::Rider;
    else if (RidingBoard(reinterpret_cast<std::uintptr_t>(PlayerEntity()))) posture = CameraPosture::Board;
    else if (stream && OnLadder()) posture = CameraPosture::Ladder;
    else if (RoomShown()) posture = CameraPosture::Room;  // from the first frame, before the head has turned the camera
    else if (stream && !AnotherCamera() && decima::RidesCarrier(PlayerEntity())) posture = CameraPosture::Floater;
    else if (const auto action = static_cast<decima::CameraAction>(foot_view & kCameraActionMask);
             // A slow frame of the care action must not show where the game's camera looks.
             !g_board.load().player && foot_at && now >= foot_at &&
             now - foot_at <= (action == decima::CameraAction::Care ? 10 * kLastsMs : kLastsMs)) {
        if (action == decima::CameraAction::Rest) posture = CameraPosture::Rest;
        else if (stream && action == decima::CameraAction::Jump) posture = CameraPosture::Jump;
        else if (stream && action == decima::CameraAction::StepOn) posture = CameraPosture::StepUp;
        else if (stream && steady.holds_act() && (action == decima::CameraAction::Stumble || action == decima::CameraAction::OnFeet))
            posture = CameraPosture::Lands;
        else if (stream && action == decima::CameraAction::Basic) posture = CameraPosture::OnFoot;
        else if (action == decima::CameraAction::Care) posture = CameraPosture::Care;
    }
    const auto cab = posture == CameraPosture::Truck ? LocalTruckCab(now) : std::nullopt;
    const auto at = QpcSeconds();
    // Out of his body he floats, and the eyes are where the game's camera is. The body lies somewhere else.
    const auto body = OutOfBody() ? std::nullopt : PlayerBody();
    FeetHeight::Tell(body ? std::optional<double>(body->position[2]) : std::nullopt, GetTickCount64());
    const auto run = steady.holds_act() ? decima::ReadPlayerRun(reinterpret_cast<std::uintptr_t>(PlayerEntity())) : std::nullopt;
    const auto view = steady.Follow(camera, body, head, turned, steered, at, stream, posture,
                                    g_room_epoch.load(std::memory_order_relaxed), CameraLift(), run && run->crouched, BreathKeepsLow());
    NoteDirections(camera, view, head, posture, steered, now, cab);
    static FootEyes lower;
    static LadderEyes lean;
    const auto ladder = OnLadder() && steady.placed()
                            ? PlayersLadder(reinterpret_cast<std::uintptr_t>(PlayerEntity())) : std::nullopt;
    const auto eyes = lean.Follow(lower.Lower(view, steady.placed(), posture, LastHeight(at).standing_cm, at), ladder, PlayerBody(), at,
                                  stream != 0);
    NoteEyes(eyes, head, steady.folded());
    return eyes;
}

const void* PlayerEntity() { return g_player.load(); }

}  // namespace ds2
