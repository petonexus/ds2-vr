#include "ds2/room_view.h"

#include <atomic>
#include <cmath>
#include <format>
#include <limits>
#include <utility>

#include "core/json.h"
#include "ds2/forced_view.h"
#include "ds2/room_ring.h"
#include "ds2/room_way.h"

namespace ds2 {
namespace {

constexpr std::uint16_t kThere = 0x100;
std::atomic<std::uint16_t> g_shown = 0;  // the place in the low byte, under `kThere`
std::atomic<const char*> g_flat = "";
constexpr float kNone = std::numeric_limits<float>::quiet_NaN();
std::atomic<float> g_shoulders = kNone;
std::atomic<int> g_losses = 0;

struct Loss {
    std::uint8_t place;
    decima::RoomHold hold;
    bool interface_shown;
};
std::optional<Loss> g_loss;

const std::optional<decima::RoomTables>& Tables() noexcept {
    static const auto tables = decima::ResolveRoomTables();
    return tables;
}

}  // namespace

std::optional<std::uint8_t> RoomStay::Follow(std::optional<std::uint8_t> place, std::uint64_t now) {
    if (place != place_) {
        place_ = place;
        since_ = now;
    }
    return place && now >= since_ && now - since_ >= kSettleMs ? place : std::nullopt;
}

RoomNow RoomStay::Look(bool drawing, bool clear, std::optional<std::uint8_t> place, std::uint64_t now) {
    const auto there = drawing && clear ? place : std::nullopt, shown = Follow(there, now);
    return {shown, there && !shown};
}

bool FollowRoomWay(bool wanted, decima::InRoom room, std::uint64_t now) noexcept {
    static RoomWay way;
    const auto view = LastForcedView(now);
    const auto& tables = Tables();
    const auto place = wanted && room.there && tables ? decima::ReadRoomPlace(*tables) : std::nullopt;
    const auto marks = place ? decima::ReadRoomMarks(*tables) : std::nullopt;
    const auto hold = place ? decima::ReadRoomHold(*tables) : decima::RoomHold{};
    const bool shown = place && RoomShown() == place;
    const bool open = way.Follow({.wanted = wanted, .in_room = room.there, .free = room.free, .place = place, .shown = shown,
                                  .covered = view.forced && !view.room && shown,
                                  .marks = marks ? std::optional(marks->shown) : std::nullopt, .held = hold.held(), .now = now});
    if (place && way.losses() > g_losses) g_loss = Loss{*place, hold, view.room};
    g_losses = way.losses();
    g_flat = room.free ? way.flat() : "";
    return open;
}

std::string TakeRoomLoss() {
    if (!g_loss) return {};
    const auto loss = *std::exchange(g_loss, std::nullopt);
    return std::format("VR: place {} of the player's room {} in first person, so the flat screen has it. Speech {:#x}, talk {}, marks busy {}, "
                       "kept {}.", loss.place, loss.interface_shown ? "lost its marks" : "was without its interface", loss.hold.speech,
                       loss.hold.talk, loss.hold.busy, loss.hold.kept);
}

const char* RoomFlat() noexcept { return g_flat; }

RoomNow SampleRoom(bool drawing, bool clear, std::uint64_t now) noexcept {
    static RoomStay stay;
    return stay.Look(drawing, clear, drawing && clear ? decima::RoomPlace() : std::nullopt, now);
}

void PublishRoom(std::optional<std::uint8_t> shown) noexcept {
    g_shown = static_cast<std::uint16_t>(shown ? kThere | *shown : 0);
    AskForRoom(shown.has_value());
    if (!shown) g_shoulders = kNone;
}

void NoteRoomShoulders(float height) noexcept { g_shoulders = height; }

std::optional<float> RoomShoulders() noexcept {
    const float height = g_shoulders;
    return std::isfinite(height) ? std::optional(height) : std::nullopt;
}

std::optional<std::uint8_t> RoomShown() noexcept {
    const auto shown = g_shown.load();
    return shown ? std::optional(static_cast<std::uint8_t>(shown)) : std::nullopt;
}

std::array<bool, 2> RoomHands(std::array<bool, 2> taken) noexcept {
    return RoomShown() == decima::kPodPlace ? std::array{true, true} : taken;
}

bool RoomTurnsThing() noexcept { return RoomShown() == decima::kTurnPlace; }

std::string RoomReport(bool interface_shown, std::uint64_t frames) {
    const auto& tables = Tables();
    const auto place = tables ? decima::ReadRoomPlace(*tables) : std::nullopt;
    const auto marked = tables ? decima::ReadRoomMarks(*tables) : std::nullopt;
    const auto marks = marked.value_or(decima::RoomMarks{});
    const auto fields = tables ? decima::ReadRoomFields(*tables) : std::nullopt;
    const auto hold = tables ? decima::ReadRoomHold(*tables) : decima::RoomHold{};
    std::string at = "[";
    for (std::size_t i = 0; i < marks.shown; ++i) {
        const auto& [action, place_of] = marks.at[i];
        at += std::format("{}[{}, {:.3f}, {:.3f}, {:.3f}]", i ? ", " : "", action, place_of[0], place_of[1], place_of[2]);
    }
    const auto held = core::Json().Add("speech", hold.speech).Add("talk", hold.talk).Add("busy", hold.busy).Add("kept", hold.kept).Text();
    const auto raw = fields ? core::Json().Add("state", fields->state).Add("waiting", fields->waiting).Add("offers", fields->offers)
                                  .Add("first", fields->first).Add("chosen", fields->chosen).Text() : std::string("null");
    return core::Json().Add("known", tables.has_value()).Raw("place", place ? std::to_string(*place) : "null")
        .Add("shown", RoomShown().has_value()).Add("interface", interface_shown).Add("marks", marks.shown).Add("marks_read", marked.has_value())
        .Add("looked_at", marks.looked_at).Add("action", marks.action).Raw("marks_at", at + "]")
        .Add("frames", frames).Add("flat", RoomFlat()).Raw("fields", raw).Add("losses", g_losses.load()).Raw("hold", held)
        .Raw("ring", RingReport()).Text();
}

}  // namespace ds2
