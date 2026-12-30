#include "ds2/forced_view.h"

#include <windows.h>

#include <atomic>

#include "ds2/find.h"
#include "ds2/room_ring.h"
#include "ds2/view_probe.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kFreshMs = 250;
std::atomic<std::uint64_t> g_marks_at = 0, g_compass_at = 0, g_notices_at = 0, g_seen_at = 0, g_ours_at = 0;
std::atomic<decima::ForcedView> g_seen{};
std::atomic<bool> g_room = false;
MarksFrames g_frames;
decima::ApplySequences* g_apply = nullptr;
static_assert(sizeof(decima::ForcedView) == 8);

bool Fresh(std::uint64_t at, std::uint64_t now) { return at && (at > now || now - at <= kFreshMs); }

bool OnPromptRequest(live::Original<decima::PromptRequest>& original, void* pads, const void* request, bool tap) {
    const auto now = GetTickCount64();
    if (TakesRoomPrompt(request, now) || (decima::IsZoomPrompt(request) && Fresh(g_ours_at, now))) return false;
    return original(pads, request, tap);
}

}  // namespace

void StartForcedView(const live::Host& host) {
    auto* place = Find(host, decima::kPromptRequest);
    if (!place || !live::Hook<OnPromptRequest>::Set(host, place)) host.log("prompts: the game goes on offering its zoom");
    g_apply = reinterpret_cast<decima::ApplySequences*>(Find(host, decima::kApplySequences));
    if (!g_apply) host.log("prompts: the player's room keeps its marks hidden in first person");
}

void UncoverInterface(bool ours) noexcept {
    g_ours_at = ours ? GetTickCount64() : 0;
    static const auto tables = decima::ResolveForcedTables();
    if (!tables) return;
    static decima::ForcedInterface interface_parts;
    const auto now = GetTickCount64();
    const bool marks = ours && Fresh(g_marks_at, now);
    auto seen = interface_parts.Follow(*tables, ours, marks, ours && Fresh(g_notices_at, now), Fresh(g_compass_at, now));
    // Also under the mod's panel, unlike the parts above: a room without its interface is one that the mod gives back (ds2/room_way.h).
    seen.room = interface_parts.ShowRoom(*tables, g_apply, g_room);
    g_seen = seen;
    g_seen_at = now;
    if (marks || seen.room) NoteMarksCamera(now);
}

void NoteMarksCamera(std::uint64_t now) noexcept {
    if (const auto made = MainCamera(now)) {
        if (auto camera = MarksCameraOf(*made)) {
            if (g_room && LastForcedView(now).room && made->head && !made->stale_head && !made->fading_head)
                camera->caption = ReadRoomCaption(*made->input);
            g_frames.Note(made->head, now, *camera);
        }
    }
}

void AskForRoom(bool shown) noexcept { g_room = shown; }

void AskForMarks(std::uint64_t now, CompassRequest compass) noexcept {
    if (compass == CompassRequest::Driver) g_compass_at = 0;
    if (compass == CompassRequest::Native) g_compass_at = now;
    g_marks_at = now;
}

void AskForNotices(std::uint64_t now) noexcept { g_notices_at = now; }

std::optional<MarksCamera> CameraOfMarks(std::uint64_t head, std::uint64_t now) noexcept {
    return g_frames.Of(head, now);
}

decima::ForcedView LastForcedView(std::uint64_t now) noexcept {
    return Fresh(g_seen_at, now) ? g_seen.load() : decima::ForcedView{};
}

}  // namespace ds2
