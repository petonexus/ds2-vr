#include "ds2/board_entry.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <cstdio>
#include <mutex>

#include "core/json.h"
#include "decima/record.h"
#include "ds2/board_return.h"
#include "ds2/find.h"
#include "ds2/ride_hint.h"
#include "ds2/view_probe.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kEntryTraceMs = 8000, kSettledMs = 650;
constexpr std::uint64_t kOfferToCutInMs = 800, kMountMs = 7000;  // the way up into a truck is the longer one
using View = std::optional<decima::BoardEntryView>;

struct Row {
    std::uint64_t before_tick = 0, after_tick = 0;
    View before, selector, after;
    std::optional<std::uint16_t> selected;
    bool head = false, same_lease = false, force = false;

    bool SameState(const Row& other) const {
        return before == other.before && selector == other.selector && after == other.after &&
               selected == other.selected && head == other.head && same_lease == other.same_lease && force == other.force;
    }
};

struct Mount {
    const void* mode = nullptr;
    std::optional<decima::BoardSelection> foot;
    std::optional<TrackedHeadLease> head;
    std::uint64_t target = 0, room = 0, cut_in = 0;
    std::uint32_t clip = 0;
    std::uint16_t selected = 0;
    bool refreshed_class = false, restored_class = false;
    bool suppressed = false, committed = false, fallback = false;
    const char* outcome = "waiting for native board mount";
};

struct Capture {
    Mount mount;
    const void* player = nullptr;
    std::uintptr_t service = 0;
    std::uint64_t began = 0, requested_release = 0, settled = 0;
    unsigned count = 0, dropped = 0;
    std::array<Row, 32> rows{};
};

struct CameraCall {
    const void *mode = nullptr, *player = nullptr;
    std::uintptr_t first_person = 0, service = 0;
    std::uint64_t began = 0;
    Row row;
    Mount mount;
    std::optional<decima::BoardSelection> selection;
    std::optional<std::uint16_t> mount_set;
    bool wrote = false, restored = false;
};

std::mutex trace_lock;
std::atomic<std::uint64_t> active_until = 0;
Capture trace;
ViewOnFoot<decima::BoardSelection> on_foot;
thread_local CameraCall camera;
std::atomic<const void*> mount_mode = nullptr;
std::uintptr_t subjective_table = 0;
const std::atomic<std::uint64_t>* room_epoch = nullptr;
bool (*controls_clear)() = nullptr;
bool queue_hooked = false, truck_exit = false, foot_scenes = false;
// The last camera that the game asked for over its own first person: what took both eyes away, when nothing here explains it.
std::atomic<std::uint64_t> clip_at = 0, clip_asked = 0, clip_marks = 0;
std::atomic<const char*> clip_kept = nullptr;  // why the game got it, or null when it stayed out
void (*scene_log)(const char*) = nullptr;

bool MountContext(const Mount& mount, const std::optional<TrackedHeadLease>& head) {
    return head && head == mount.head && room_epoch && mount.room == room_epoch->load(std::memory_order_relaxed) &&
           controls_clear && controls_clear();
}

// These say why the game gets its scene, or null when the scene stays out.
const char* KeepsMountCutIn(const void* service, std::uint32_t clip, const void* vehicle, std::uint64_t now) {
    const auto head = ReadTrackedHeadLease(now);
    const std::lock_guard lock(trace_lock);
    auto& mount = trace.mount;
    if (!trace.began || now < trace.began || now >= active_until || mount.suppressed) return "no press of his that gets on";
    mount.cut_in = now;
    mount.clip = clip;
    if (now - trace.began > kOfferToCutInMs || !mount.foot || !mount.target)
        return mount.outcome = "no recent verified foot view and selected board offer";
    if (!MountContext(mount, head) || head->service != reinterpret_cast<std::uintptr_t>(service))
        return mount.outcome = "mount lost tracked context";
    const auto mode = decima::ReadBoardEntryView(mount.mode, subjective_table, trace.player);
    const auto native = decima::ReadBoardSelection(mount.mode, subjective_table);
    if (!mode || !mode->own || !mode->module_player || !native || !native->SameOwner(*mount.foot) || !native->BoundMount(mount.target) ||
        native->classification != 0xff || native->set != mount.foot->set || (native->flags & (1u << 31)))
        return mount.outcome = "mount camera or vehicle binding changed";
    if (!decima::BoardMountQueueAllowed() || !decima::MatchBoardMountQueue(service, vehicle, mount.target))
        return mount.outcome = "mount clip target or camera queue changed";
    mount.suppressed = true;
    mount.outcome = "board cut-in omitted";
    mount_mode = mount.mode;
    return nullptr;
}

// The step onto a ladder and a heavy gun off the ground go on in the player's own view. The hands stay his, and nothing jumps.
const char* KeepsFootScene(const void* service, std::uint32_t clip, std::uint64_t marks, std::uint64_t now) {
    if (!foot_scenes) return "the two actions are not as this build has them";
    if (!decima::FootSceneCaller(clip)) return "another action asked for it";
    const auto head = ReadTrackedHeadLease(now);
    if (!head) return "no tracked head";
    if (head->service != reinterpret_cast<std::uintptr_t>(service)) return "another camera service";
    if (!controls_clear || !controls_clear()) return "a menu or the panel is open";
    if (!decima::BoardMountQueueAllowed()) return "a scene of the story";
    return decima::CameraSceneWaits(marks) ? "another scene waits" : nullptr;
}

const char* KeepsScene(const void* service, std::uint32_t clip, std::uint32_t kind, std::uint32_t flags, const void* vehicle, bool delayed,
                       std::uint64_t marks, std::uint64_t now) {
    if (decima::BoardMountClip(clip, kind, flags, delayed))
        return now >= active_until || !decima::BoardMountCaller() ? "no press of his that gets on" : KeepsMountCutIn(service, clip, vehicle, now);
    if (decima::TruckExitClip(clip, flags, delayed))
        return !truck_exit || !decima::TruckExitCaller(clip) ? "not from the way out" : KeepsExitClip(service, vehicle, decima::JumpOffClip(clip), now);
    if (decima::FootScene(clip, flags, vehicle, delayed)) return KeepsFootScene(service, clip, marks, now);
    return "not a scene that the mod leaves out";
}

void OnQueueCameraClip(live::Original<decima::QueueCameraClip>& original, void* service, std::uint32_t clip,
                       std::uint32_t kind, std::uint32_t flags, const void* vehicle, bool delayed) {
    const DWORD error = GetLastError();
    const auto now = GetTickCount64(), marks = decima::CameraQueueMarks(service);
    const auto* kept = KeepsScene(service, clip, kind, flags, vehicle, delayed, marks, now);
    const bool skip = !kept;
    clip_kept.store(kept, std::memory_order_relaxed);
    clip_marks.store(marks, std::memory_order_relaxed);
    // Once for a scene that is asked for again and again.
    if (scene_log && (static_cast<std::uint32_t>(clip_asked.load(std::memory_order_relaxed)) != clip ||
                      now - clip_at.load(std::memory_order_relaxed) > 1000)) {
        char line[160];
        std::snprintf(line, sizeof line, "scene %08X with mask %X %s, queue marks %012llX", clip, flags, kept ? kept : "stays out",
                      static_cast<unsigned long long>(marks & 0xFFFF'FFFF'FFFF));
        scene_log(line);
    }
    clip_asked.store(clip | std::uint64_t{flags & 0xFFFF} << 32 | std::uint64_t{kind & 0xFF} << 48 | std::uint64_t{skip} << 63, std::memory_order_relaxed);
    clip_at.store(now, std::memory_order_relaxed);
    SetLastError(error);
    if (!skip) original(service, clip, kind, flags, vehicle, delayed);
}

// The host may catch a native selector fault before C++ destructors run.
std::uint16_t SelectWithBoardClass(live::Original<decima::SubjectiveParameter>& original, void* module, void* blend) {
    std::uint16_t chosen;
    __try {
        chosen = original(module, blend);
    } __finally {
        const DWORD error = GetLastError();
        camera.restored = decima::ChangeMountClassification(camera.mode, camera.first_person, *camera.selection,
                                                            camera.mount.target, true);
        SetLastError(error);
    }
    return chosen;
}

bool ConfirmMount(Mount& mount, const std::optional<decima::BoardSelection>& after,
                  const std::optional<TrackedHeadLease>& head, std::uint64_t now, bool force) {
    if (!mount.suppressed || mount.committed || mount.mode != camera.mode) return false;
    if (camera.wrote) {
        mount.refreshed_class = true;
        mount.restored_class = camera.restored;
        mount.selected = camera.mount_set.value_or(0);
    }
    const bool same_mount = camera.row.after && after && after->SameOwner(*mount.foot) &&
                            after->vehicle == mount.target && after->action == 14;
    const bool verified = same_mount && after->BoundMount(mount.target) && MountContext(mount, head);
    if (!mount.fallback && verified && after->MountApplied(mount.target)) {
        mount.committed = camera.wrote ?
            camera.restored && camera.mount_set == decima::SeatSet(mount.target) &&
                decima::ChangeMountClassification(camera.mode, camera.first_person, *camera.selection, mount.target, false) :
            after->classification == mount.target >> 56;
        if (mount.committed) {
            mount.outcome = "native board selection kept";
            mount_mode = nullptr;
            return false;
        }
    }
    const bool waiting = !camera.wrote && verified && after->classification == 0xff &&
                         after->set == mount.foot->set && !(after->flags & (1u << 31)) &&
                         now >= mount.cut_in && now - mount.cut_in <= kMountMs;
    if (!waiting || mount.fallback) {
        mount.fallback = true;
        mount.outcome = "using native camera release";
        if (!same_mount || !force) mount_mode = nullptr;
    }
    // Hold the request for the ordinary VR release until the service drops it. Never release a different player's camera.
    return mount.fallback && same_mount && force;
}

std::string ViewJson(const View& view) {
    if (!view) return "null";
    return core::Json().Add("set", view->set).Add("kind", view->kind).Add("action", view->action)
        .Add("own_view", view->own).Add("module_player", view->module_player).Add("subject_flag", (view->flags & 4) != 0)
        .Add("driving", (view->flags & (1u << 31)) != 0).Add("request", view->request).Add("priority", view->priority)
        .Add("pending_module", view->pending).Add("alternate", view->alternate).Add("parameter_locked", view->parameter_locked)
        .Raw("classification", view->classification ? std::to_string(*view->classification) : "null")
        .Raw("vehicle_type", view->vehicle_type ? std::to_string(*view->vehicle_type) : "null").Text();
}

}  // namespace

void StartBoardEntry(const live::Host& host, std::uintptr_t table, const std::atomic<std::uint64_t>& room,
                     bool (*controls_available)()) {
    subjective_table = table;
    room_epoch = &room;
    controls_clear = controls_available;
    scene_log = host.log;
    auto* place = Find(host, decima::kQueueCameraClip);
    truck_exit = decima::IsTruckExitQueue();
    foot_scenes = decima::AreFootSceneQueues();
    queue_hooked = decima::IsBoardMountQueue(place) && live::Hook<OnQueueCameraClip>::Set(host, place);
}

void NoteBoardEntryPress(const void* player, std::uint64_t target, std::uint64_t now) {
    if (!player) return;
    const auto head = ReadTrackedHeadLease(now);
    const std::lock_guard lock(trace_lock);
    if (mount_mode && now < active_until && player == trace.player) return;
    trace = {};
    trace.player = player;
    trace.service = head ? head->service : 0;
    trace.began = now;
    trace.mount.head = head;
    trace.mount.target = target;
    trace.mount.room = room_epoch ? room_epoch->load(std::memory_order_relaxed) : 0;
    if (const auto* before = target ? on_foot.Before(player, now) : nullptr) {
        trace.mount.mode = before->mode;
        trace.mount.foot = before->view;
    }
    mount_mode = nullptr;
    active_until = now + kEntryTraceMs;
}

void NoteBoardEntryRelease(std::uint64_t now) {
    if (now >= active_until) return;
    const std::lock_guard lock(trace_lock);
    if (now >= trace.began && now < active_until && !trace.requested_release) trace.requested_release = now;
}

void CancelBoardEntry() {
    if (GetTickCount64() >= active_until && !mount_mode) return;
    const std::lock_guard lock(trace_lock);
    if (!trace.mount.suppressed) trace.mount.target = 0;
    else if (!trace.mount.committed) trace.mount.fallback = true;
}

void ClearBoardEntry() {
    const std::lock_guard lock(trace_lock);
    active_until = 0;
    mount_mode = nullptr;
    trace = {};
    on_foot.Drop();
}

bool BoardEntryOwnsSteering(const void* mode, std::uint64_t now) {
    return now < active_until && mount_mode.load(std::memory_order_relaxed) == mode;
}

bool BeginBoardEntryCamera(const void* mode, std::uintptr_t first_person, std::uint64_t now) {
    if (!mode || camera.mode) return false;
    const DWORD error = GetLastError();
    if (now >= active_until && mount_mode.load() != mode) {
        if (const auto native = queue_hooked ? decima::ReadBoardSelection(mode, first_person) : std::nullopt;
            native && native->player && native->CanStartMount()) {
            const std::lock_guard lock(trace_lock);
            on_foot.Keep(mode, *native, now);
        }
        SetLastError(error);
        return false;
    }
    {
        const std::lock_guard lock(trace_lock);
        if (trace.player && now >= trace.began && (now < active_until || mount_mode.load() == mode)) {
            camera = {};
            camera.mode = mode;
            camera.player = trace.player;
            camera.first_person = first_person;
            camera.service = trace.service;
            camera.began = trace.began;
            camera.mount = trace.mount;
        }
    }
    if (camera.mode) {
        camera.row.before_tick = now;
        camera.row.before = decima::ReadBoardEntryView(mode, first_person, camera.player);
        if (queue_hooked && camera.mount.target && !camera.mount.suppressed && camera.row.before &&
            camera.row.before->action == 1) {
            const auto native = decima::ReadBoardSelection(mode, first_person);
            const auto head = ReadTrackedHeadLease(now);
            if (native && native->player == camera.player && native->CanStartMount() && MountContext(camera.mount, head)) {
                const std::lock_guard lock(trace_lock);
                if (trace.began == camera.began && trace.mount.target == camera.mount.target && !trace.mount.suppressed) {
                    trace.mount.mode = mode;
                    trace.mount.foot = native;
                }
            }
        }
    }
    SetLastError(error);
    return camera.mode != nullptr;
}

bool EndBoardEntryCamera(bool completed) {
    if (!completed) {
        camera.mode = nullptr;
        return false;
    }
    const DWORD error = GetLastError();
    const auto now = GetTickCount64();
    auto& row = camera.row;
    row.after_tick = now;
    row.after = decima::ReadBoardEntryView(camera.mode, camera.first_person, camera.player);
    const bool claimed = camera.mount.suppressed && !camera.mount.committed && camera.mount.mode == camera.mode;
    const auto after = claimed ? decima::ReadBoardSelection(camera.mode, camera.first_person) : std::nullopt;
    bool release = false;
    if (row.before || row.selector || row.after || claimed) {
        const auto head = ReadTrackedHeadLease(now);
        row.head = head.has_value();
        row.same_lease = head && head == camera.mount.head;
        row.force = camera.service && decima::CameraFlagStillEnabled(camera.service);
        const std::lock_guard lock(trace_lock);
        if (trace.began == camera.began && claimed)
            release = ConfirmMount(trace.mount, after, head, now, row.force);
        if (trace.began == camera.began && now < active_until) {
            if (camera.wrote && trace.mount.committed)
                row.after = decima::ReadBoardEntryView(camera.mode, camera.first_person, camera.player);
            if (!trace.count || !row.SameState(trace.rows[trace.count - 1])) {
                if (trace.count < trace.rows.size()) trace.rows[trace.count++] = row;
                else ++trace.dropped;
            }
            const auto& seen = row.after;
            const bool settled = seen && seen->own && seen->module_player && seen->action == 14 && seen->set >= 181 && seen->set <= 183 &&
                                 (seen->flags & 0x80000004u) == 0x80000004u && row.head;
            if (!settled) trace.settled = 0;
            else if (!trace.settled) trace.settled = now;
            else if (now - trace.settled >= kSettledMs) active_until = 0;
        }
    }
    camera.mode = nullptr;
    SetLastError(error);
    return release;
}

std::uint16_t ReadBoardEntryParameter(live::Original<decima::SubjectiveParameter>& original, void* module, void* blend) {
    if (!camera.mode) return original(module, blend);
    const DWORD error = GetLastError();
    const auto input = decima::ReadBoardEntryView(camera.mode, camera.first_person, camera.player);
    bool wrote = false;
    if (camera.mount.suppressed && !camera.mount.committed && !camera.mount.fallback &&
        camera.mount.mode == camera.mode && !camera.selection && input && input->module == module &&
        (input->flags & (1u << 31))) {
        const auto now = GetTickCount64();
        const auto native = decima::ReadBoardSelection(camera.mode, camera.first_person);
        const auto head = ReadTrackedHeadLease(now);
        if (now >= camera.mount.cut_in && now - camera.mount.cut_in <= kMountMs && native &&
            native->SameOwner(*camera.mount.foot) && native->CanRefreshMount(camera.mount.target) &&
            MountContext(camera.mount, head) && decima::BoardMountSelectorCaller()) {
            const std::lock_guard lock(trace_lock);
            if (now < active_until && trace.began == camera.began && !trace.mount.fallback && !trace.mount.committed) {
                camera.selection = native;
                wrote = decima::ChangeMountClassification(camera.mode, camera.first_person, *native, camera.mount.target, false);
                camera.wrote = wrote;
            }
        }
    }
    SetLastError(error);
    const auto chosen = wrote ? SelectWithBoardClass(original, module, blend) : original(module, blend);
    if (wrote) camera.mount_set = chosen;
    if (input && input->module == module) {
        camera.row.selector = input;
        camera.row.selected = chosen;
    }
    return chosen;
}

std::string LastClipReport() {
    const auto at = clip_at.load(std::memory_order_relaxed), asked = clip_asked.load(std::memory_order_relaxed);
    const auto* kept = clip_kept.load(std::memory_order_relaxed);
    if (!at) return "null";
    return core::Json().Add("tick_ms", at).Add("clip", static_cast<std::uint32_t>(asked)).Add("flags", static_cast<unsigned>(asked >> 32 & 0xFFFF))
        .Add("kind", static_cast<unsigned>(asked >> 48 & 0xFF)).Add("omitted", (asked >> 63) != 0)
        .Add("marks", clip_marks.load(std::memory_order_relaxed)).Add("kept", kept ? kept : "").Text();
}

std::string BoardEntryReport() {
    std::optional<Capture> saved;
    {
        const std::lock_guard lock(trace_lock);
        if (!trace.began) return "null";
        saved.emplace(trace);
    }
    const auto& snapshot = *saved;
    std::string rows = "[";
    for (unsigned at = 0; at < snapshot.count; ++at) {
        const auto& row = snapshot.rows[at];
        if (at) rows += ',';
        rows += core::Json().Add("before_tick_ms", row.before_tick).Add("after_tick_ms", row.after_tick)
            .Add("tracked_head", row.head).Add("same_lease", row.same_lease)
            .Raw("original_service_forced", snapshot.service ? (row.force ? "true" : "false") : "null")
            .Raw("before", ViewJson(row.before)).Raw("selector", ViewJson(row.selector))
            .Raw("selected_set", row.selected ? std::to_string(*row.selected) : "null")
            .Raw("after", ViewJson(row.after)).Text();
    }
    const auto& mount = snapshot.mount;
    const auto camera_clip = core::Json().Add("available", queue_hooked).Add("tick_ms", mount.cut_in).Add("clip", mount.clip)
        .Add("suppressed", mount.suppressed).Add("committed", mount.committed).Add("fallback", mount.fallback)
        .Add("refreshed_class", mount.refreshed_class).Add("restored_class", mount.restored_class)
        .Add("selected_set", mount.selected)
        .Add("outcome", mount.outcome).Text();
    return core::Json().Add("press_tick_ms", snapshot.began).Add("release_requested_ms", snapshot.requested_release)
        .Add("settled_tick_ms", snapshot.settled).Add("dropped", snapshot.dropped).Raw("cut_in", camera_clip)
        .Raw("rows", rows + "]").Text();
}

}  // namespace ds2
