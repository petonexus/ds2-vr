#include "ds2/board_return.h"

#include <windows.h>

#include <atomic>
#include <mutex>
#include <optional>

#include "core/json.h"
#include "decima/menu.h"
#include "ds2/bar_hands.h"
#include "ds2/board_entry.h"
#include "ds2/care_action.h"
#include "ds2/far_mark.h"
#include "ds2/drink_action.h"
#include "ds2/find.h"
#include "ds2/forced_view.h"
#include "ds2/prompt_icons.h"
#include "ds2/view_probe.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kRideMs = 100, kClipMs = 800;
constexpr std::uint64_t kExitMs = 4000;  // the way out of a truck takes 2.1 s
constexpr std::uint64_t kJumpMs = 9000;  // a jump off one under way 4.5 s, with the roll and the way back onto the feet

struct Ride {
    const void *mode = nullptr, *player = nullptr;
    std::uint64_t visit = 0, at = 0;
};

struct Exit {
    Ride ride;
    decima::BoardSelection native;
    std::optional<TrackedHeadLease> head;
    std::uint64_t room, at;
    bool jump = false;

    bool Over(std::uint64_t now) const { return now < at || now - at > (jump ? kJumpMs : kExitMs); }
};

struct Observation {
    std::optional<decima::BoardSelection> before, after;
    std::uint64_t visit = 0, exit = 0, at = 0;
    std::uint16_t selected = 0;
    bool same_owner = false, same_visit = false, same_room = false, same_lease = false;
    bool tracked_at_exit = false, tracked_now = false, menu = false, controls = false, eligible = false;
    bool wrote = false, restored = false, committed = false, look_seeded = false, clip_omitted = false;
    const char* outcome = "waiting for native board exit";
};

struct CameraPass {
    void* mode = nullptr;
    std::optional<Exit> exit;
    std::optional<decima::CameraLook> look;
    Observation seen;
    const std::atomic<std::uint64_t>* room = nullptr;
    std::uint64_t generation = 0;
};

std::atomic<bool> installed = false, exit_pending = false;
std::mutex selection_lock;
Ride ride;
std::optional<Exit> pending;
Observation latest;
std::uint64_t generation = 0;
DirectionCheck walked, rode;
CabCheck cab;
LeverCheck lever;
thread_local CameraPass pass;
std::uintptr_t first_person = 0;
const std::atomic<std::uint64_t>* room_epoch = nullptr;
const void *menu_ui = nullptr, *menu_update = nullptr;
bool (*vr_controls)() = nullptr;

bool MenuClear() { return decima::ExplorationMenuClear(menu_ui, menu_update) == true; }

void ClearExit() {
    pending.reset();
    exit_pending = false;
}

void FinishPass(Observation observation) {
    const std::lock_guard lock(selection_lock);
    if (generation != pass.generation) return;
    latest = observation;
    if (pass.exit && pending && pending->at == pass.exit->at && pending->ride.visit == pass.exit->ride.visit) ClearExit();
}

// The host's fault fence can skip C++ destructors. Restore our byte before a selector fault reaches that fence.
std::uint16_t SelectWithFootClass(live::Original<decima::SubjectiveParameter>& original, void* module, void* blend) {
    std::uint16_t chosen;
    __try {
        chosen = original(module, blend);
    } __finally {
        const DWORD error = GetLastError();
        pass.seen.restored = decima::ChangeBoardClassification(pass.mode, first_person, *pass.seen.before, true);
        SetLastError(error);
    }
    return chosen;
}

std::uint16_t SelectParameter(live::Original<decima::SubjectiveParameter>& original, void* module, void* blend) {
    if (!pass.mode || !pass.exit || pass.seen.before)
        return ReadBoardEntryParameter(original, module, blend);
    const DWORD error = GetLastError();
    const auto native = decima::ReadBoardSelection(pass.mode, first_person);
    if (!native || native->module != module || native->action != 1) {
        SetLastError(error);
        return original(module, blend);
    }
    auto& seen = pass.seen;
    seen.at = GetTickCount64();
    seen.before = native;
    seen.same_owner = native->SameOwner(pass.exit->native);
    seen.same_room = pass.room->load(std::memory_order_relaxed) == pass.exit->room;
    const auto head = ReadTrackedHeadLease(seen.at);
    seen.tracked_at_exit = pass.exit->head.has_value();
    seen.tracked_now = head.has_value();
    seen.same_lease = head && head == pass.exit->head;
    seen.menu = MenuClear();
    seen.controls = ControlsAvailable();
    const bool recent = !pass.exit->Over(seen.at);
    {
        const std::lock_guard lock(selection_lock);
        seen.same_visit = pending && generation == pass.generation && ride.visit == pass.exit->ride.visit &&
                          pending->at == pass.exit->at && pending->ride.visit == ride.visit;
        seen.eligible = recent && seen.same_owner && seen.same_visit && seen.same_room && seen.same_lease &&
                        seen.menu && seen.controls && native->CanRefresh();
        if (seen.eligible)
            seen.wrote = decima::ChangeBoardClassification(pass.mode, first_person, *native, false);
    }
    seen.outcome = !seen.eligible ? "blocked" : seen.wrote ? "classification refreshed" : "classification refresh refused";
    SetLastError(error);
    seen.selected = seen.wrote ? SelectWithFootClass(original, module, blend) : original(module, blend);
    const DWORD selector_error = GetLastError();
    if (seen.restored && pass.look && pass.room->load(std::memory_order_relaxed) == pass.exit->room &&
        ReadTrackedHeadLease(GetTickCount64()) == pass.exit->head) {
        // The caller has chosen its walking parameters but still holds the board set. Give this first update the look.
        const std::lock_guard lock(selection_lock);
        if (pending && generation == pass.generation && pending->at == pass.exit->at && ride.visit == pass.exit->ride.visit)
            seen.look_seeded = decima::WriteBoardExitLook(pass.mode, first_person, *native, seen.selected, *pass.look);
    }
    SetLastError(selector_error);
    return seen.selected;
}

std::uint16_t OnParameter(live::Original<decima::SubjectiveParameter>& original, void* module, void* blend) {
    DWORD error = GetLastError();
    BeforeCareChoice(module, ControlsAvailable());
    SetLastError(error);
    const auto chosen = SelectParameter(original, module, blend);
    error = GetLastError();
    const bool ours = ControlsAvailable();
    UncoverInterface(ours);  // the module has just hidden the game's prompts, because the view is forced
    AfterCareChoice(module, ours);
    OfferFarMark(module, ours);
    SetLastError(error);
    return chosen;
}

void UpdateCamera(live::Original<decima::CameraModeUpdate>& original, void* mode, float seconds) {
    __try {
        original(mode, seconds);
    } __finally {
        pass.mode = nullptr;
    }
}

std::string SelectionJson(const std::optional<decima::BoardSelection>& value) {
    if (!value) return "null";
    return core::Json().Add("action", value->action).Add("set", value->set).Add("classification", value->classification)
        .Add("empty_vehicle", value->vehicle == UINT64_MAX).Add("first_person", (value->flags & 4) != 0)
        .Add("driving", (value->flags & (1u << 31)) != 0).Add("request", value->request)
        .Add("priority", value->priority).Add("transition", value->transition).Text();
}

}  // namespace

bool ControlsAvailable() { return vr_controls && vr_controls(); }

void StartBoardSelection(const live::Host& host, std::uintptr_t table, const std::atomic<std::uint64_t>& room,
                         bool (*controls_available)()) {
    first_person = table;
    room_epoch = &room;
    menu_ui = host.place("DSUISplashScreenMenuFunction title UI load");
    menu_update = host.place("DSUIRootMenuController update");
    vr_controls = controls_available;
    auto* place = Find(host, decima::kSubjectiveParameter);
    installed = decima::IsSubjectiveParameter(place, first_person) && live::Hook<OnParameter>::Set(host, place);
    if (!installed) return;
    StartForcedView(host);
    StartCare(host);
    StartFarMark(host, table);
    StartDrinks(host);
    StartPromptIcons(host);
    StartBoardEntry(host, table, room, [] { return MenuClear() && ControlsAvailable(); });
}

void StopBoardSelection() {
    ClearBoardEntry();
    const std::lock_guard lock(selection_lock);
    installed = false;
    ClearExit();
    ride = {};
    latest = {};
    ++generation;
}

void NoteBoardRide(const void* mode, const void* player, std::uint64_t visit, std::uint64_t now) {
    if (!installed || !visit) return;
    const std::lock_guard lock(selection_lock);
    if (pending && (pending->ride.visit != visit || pending->ride.mode != mode || pending->ride.player != player))
        ClearExit();
    ride = {mode, player, visit, now};
}

void NoteNativeBoardExit(const void* player, std::uint64_t room, std::uint64_t now) {
    if (!installed) return;
    const std::lock_guard lock(selection_lock);
    if (!installed || !ride.visit || ride.player != player || now < ride.at || now - ride.at > kRideMs || pending) return;
    const auto native = decima::ReadBoardSelection(ride.mode, first_person);
    if (!native || native->player != player || native->action != 14 || !native->Seated() ||
        (native->flags & 0x80000004u) != 0x80000004u || native->vehicle == UINT64_MAX || native->transition) return;
    pending = Exit{ride, *native, ReadTrackedHeadLease(now), room, now};
    walked = {};
    latest = {.before = native, .visit = ride.visit, .exit = now, .at = now, .outcome = "native exit accepted"};
    exit_pending = true;
}

const char* KeepsExitClip(const void* service, const void* vehicle, bool jump, std::uint64_t now) {
    const auto head = ReadTrackedHeadLease(now);
    const std::lock_guard lock(selection_lock);
    if (!installed || !pending || now < pending->at || now - pending->at > kClipMs) return "no way out of his own just before";
    const auto kept = [&]() -> const char* {
        if (!head || head != pending->head || head->service != reinterpret_cast<std::uintptr_t>(service)) return "another tracked head on the way out";
        if (!room_epoch || room_epoch->load(std::memory_order_relaxed) != pending->room) return "another room on the way out";
        if (!MenuClear() || !ControlsAvailable()) return "a menu or the panel is open on the way out";
        const auto native = decima::ReadBoardSelection(pending->ride.mode, first_person);
        if (!native || !native->SameOwner(pending->native) || native->vehicle != pending->native.vehicle || native->action != 14 ||
            !native->Seated() || native->request != 299 || native->priority || native->transition) return "the driver's camera changed on the way out";
        if (!decima::BoardMountQueueAllowed()) return "a scene of the story on the way out";
        return decima::MatchBoardMountQueue(service, vehicle, native->vehicle) ? nullptr : "another vehicle, or a scene that waits, on the way out";
    }();
    pending->jump = jump && !kept;
    latest.outcome = kept ? "exit cut-in left to the game" : "exit cut-in omitted";
    latest.clip_omitted = !kept;
    return kept;
}

static BoardCameraUpdate RunBoardExit(live::Original<decima::CameraModeUpdate>& original, void* mode, float seconds,
                                     const std::atomic<std::uint64_t>& room, std::uint64_t now,
                                     std::optional<decima::CameraLook> look) {
    if (!exit_pending || pass.mode) {
        original(mode, seconds);
        return {};
    }
    pass = {};
    {
        const std::lock_guard lock(selection_lock);
        if (pending && (pending->Over(now) ||
                        pending->ride.mode != mode || pending->room != room.load(std::memory_order_relaxed))) {
            latest.outcome = "native exit expired or camera context changed";
            ClearExit();
        }
        if (pending && pending->ride.mode == mode) {
            pass = {mode, pending, look, {.visit = pending->ride.visit, .exit = pending->at, .at = now,
                                          .clip_omitted = latest.clip_omitted}, &room, generation};
        }
    }
    if (!pass.exit) {
        original(mode, seconds);
        return {};
    }
    UpdateCamera(original, mode, seconds);
    const DWORD error = GetLastError();
    const auto after = decima::ReadBoardSelection(mode, first_person);
    if (pass.seen.before || (after && after->action == 1) || !after || !after->SameOwner(pass.exit->native)) {
        auto& seen = pass.seen;
        if (!seen.before) seen.outcome = "no matching parameter selection";
        seen.after = after;
        if (seen.wrote) {
            const auto head = ReadTrackedHeadLease(GetTickCount64());
            if (seen.restored && after && after->SameOwner(*seen.before) && after->Applied() &&
                after->set == seen.selected && decima::ReadLook(mode, first_person) &&
                room.load(std::memory_order_relaxed) == pass.exit->room &&
                head && head == pass.exit->head && MenuClear() && ControlsAvailable()) {
                const std::lock_guard lock(selection_lock);
                if (pending && generation == pass.generation &&
                    pending->at == pass.exit->at && ride.visit == pass.exit->ride.visit)
                    seen.committed = decima::ChangeBoardClassification(mode, first_person, *seen.before, false);
            }
            if (seen.committed) seen.after = decima::ReadBoardSelection(mode, first_person);
            seen.outcome = seen.committed ? "walking selection kept" : "using native camera release";
        }
        FinishPass(seen);
    }
    SetLastError(error);
    return {pass.seen.wrote && !pass.seen.committed, pass.seen.committed && pass.seen.look_seeded};
}

BoardCameraUpdate RunBoardSelection(live::Original<decima::CameraModeUpdate>& original, void* mode, float seconds,
                                    const std::atomic<std::uint64_t>& room, std::uint64_t now,
                                    std::optional<decima::CameraLook> look) {
    if (!BeginBoardEntryCamera(mode, first_person, now)) return RunBoardExit(original, mode, seconds, room, now, look);
    bool completed = false, entry_release = false;
    BoardCameraUpdate result;
    __try {
        result = RunBoardExit(original, mode, seconds, room, now, std::nullopt);
        completed = true;
    } __finally {
        entry_release = EndBoardEntryCamera(completed);
    }
    return {result.release || entry_release, result.steered && !entry_release};
}

void CancelBoardSelection() {
    CancelBoardEntry();
    if (!installed) return;
    const std::lock_guard lock(selection_lock);
    if (!pending && !ride.visit) return;
    if (pending) latest.outcome = "menu or session ended before selection";
    ClearExit();
    ride = {};
    ++generation;
}

void NoteWalkDirection(const DirectionSample& now) {
    const std::lock_guard lock(selection_lock);
    walked.Follow(now);
}

void NoteBoardDirection(const DirectionSample& now) {
    const std::lock_guard lock(selection_lock);
    rode.Follow(now);
}

void NoteCab(bool entered, const std::optional<CabEyes>& eyes, float heading) {
    const std::lock_guard lock(selection_lock);
    if (entered) cab = {}, lever = {};
    cab.Follow(eyes, heading);
}

void NoteLever(std::optional<float> missed, float joint_apart) {
    const std::lock_guard lock(selection_lock);
    if (missed) lever.Follow(*missed, joint_apart);
    else lever.Lose();
}

std::string BoardSelectionReport() {
    const std::lock_guard lock(selection_lock);
    return core::Json().Add("available", installed.load())
        .Add("visit", latest.visit).Add("exit_tick_ms", latest.exit).Add("tick_ms", latest.at)
        .Add("outcome", latest.outcome).Add("selected_set", latest.selected)
        .Add("same_owner", latest.same_owner).Add("same_visit", latest.same_visit).Add("same_room", latest.same_room)
        .Add("same_lease", latest.same_lease).Add("tracked_at_exit", latest.tracked_at_exit).Add("tracked_now", latest.tracked_now)
        .Add("menu_clear", latest.menu).Add("controls_available", latest.controls)
        .Add("wrote", latest.wrote)
        .Add("restored", latest.restored).Add("committed", latest.committed)
        .Add("look_seeded", latest.look_seeded).Add("clip_omitted", latest.clip_omitted)
        .Raw("before", SelectionJson(latest.before)).Raw("after", SelectionJson(latest.after))
        .Raw("walk", walked.Text()).Raw("ride", rode.Text()).Raw("cab", cab.Text()).Raw("lever", lever.Text())
        .Raw("bars", BarSummary()).Raw("last_clip", LastClipReport()).Text();
}

}  // namespace ds2
