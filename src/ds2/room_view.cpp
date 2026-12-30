#include "ds2/room_view.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <format>
#include <limits>
#include <utility>

#include "core/json.h"
#include "core/subtitles.h"
#include "decima/piece_facts.h"
#include "ds2/forced_view.h"
#include "ds2/room_action.h"
#include "ds2/room_ring.h"
#include "ds2/room_way.h"
#include "ds2/steering.h"
#include "render/panel_ui.h"
#include "xr/convert.h"

namespace ds2 {
namespace {

constexpr std::uint16_t kThere = 0x100, kActing = 0x200;
std::atomic<std::uint64_t> g_action_frames = 0;
std::atomic<std::uint16_t> g_shown = 0;  // the place in the low byte, under `kThere`
std::atomic<const char*> g_flat = "";
constexpr float kNone = std::numeric_limits<float>::quiet_NaN();
std::atomic<float> g_shoulders = kNone;
std::atomic<int> g_losses = 0;
std::atomic<std::uint64_t> g_sleep_frames = 0, g_pack_frames = 0;
std::atomic<std::uint64_t> g_morning_frames = 0, g_night_frames = 0, g_paired_frames = 0;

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

std::uintptr_t RoomTextTable() noexcept {
    static const auto table = decima::ResolvePieceText();
    return table;
}

struct Extent {
    float left = INFINITY, right = -INFINITY, bottom = INFINITY, top = -INFINITY;
};

bool Project(const core::PanelPlane& plane, const core::Pose& eye, Extent& span) noexcept {
    for (float u : {-.5f, .5f}) for (float v : {-.5f, .5f}) {
        const auto at = plane.pose.position + core::Rotate(plane.pose.orientation, {u * plane.width, v * plane.height, 0});
        const auto ray = core::Rotate(core::Conjugate(eye.orientation), at - eye.position);
        if (!(ray.z < 0)) return false;
        const auto x = ray.x / -ray.z, y = ray.y / -ray.z;
        if (!std::isfinite(x) || !std::isfinite(y)) return false;
        span.left = std::min(span.left, x);
        span.right = std::max(span.right, x);
        span.bottom = std::min(span.bottom, y);
        span.top = std::max(span.top, y);
    }
    return true;
}

bool Visible(const core::PanelPlane& card, const xr::StereoFrame& frame, const xr::Overlay& corner, bool above) noexcept {
    if (corner.draw && !xr::IsValidOverlay(corner.plane, corner.width, corner.height)) return false;
    for (const auto& view : frame.views) {
        if (!xr::IsPlaced(view.pose)) return false;
        const auto eye = xr::ToCore(view.pose);
        Extent words;
        if (!Project(card, eye, words)) return false;
        if (above && !(words.bottom > 0 && words.top < .65f)) return false;  // within 33 degrees above the gaze
        if (corner.draw) {
            Extent other;
            if (!Project({xr::ToCore(corner.plane.pose), corner.plane.width, corner.plane.height}, eye, other)) return false;
            constexpr float gap = .03f;
            const bool beside = words.left > other.right + gap || words.right < other.left - gap;
            const bool below = words.top < other.bottom - gap;
            if (words.bottom <= other.top + gap && (above || (!beside && !below))) return false;
        }
        const auto& f = view.fov;
        constexpr float inset = .85f;
        const auto left = std::tan(f.angleLeft) * inset, right = std::tan(f.angleRight) * inset;
        const auto top = std::tan(f.angleUp) * inset, bottom = std::tan(f.angleDown) * inset;
        if (!(left < 0 && right > 0 && bottom < 0 && top > 0 && std::isfinite(right - left) && std::isfinite(top - bottom))) return false;
        if (!(left < words.left && words.right < right && bottom < words.bottom && words.top < top)) return false;
    }
    return true;
}

}  // namespace

core::PanelPlane RoomCaption::Plane(core::Pose centre, float away) const noexcept {
    const float width = away * kWidth;
    centre.position = centre.position + core::Rotate(centre.orientation, {away * x, away * y, 0});
    return {centre, width, width * render::kRideHeight / render::kRideWidth};
}

// The subtitle strip can contain a second mark. Never try to decide which pixels are speech. A single
// confirmed time can go above the whole interface, parallel to it and at the same depth in both eyes.
std::optional<core::PanelPlane> RoomCaption::Place(const xr::Overlay& marks, float away, bool band, const xr::StereoFrame& frame,
                                                   const xr::Overlay& corner, std::optional<core::Pose> turn) const noexcept {
    if (!(away > 0) || !std::isfinite(away) || !xr::IsValidOverlay(marks.plane, marks.width, marks.height)) return {};
    const auto centre = xr::ToCore(marks.plane.pose);
    auto card = Plane(centre, away);
    const auto visible = [&](bool above) {
        if (!Visible(card, frame, corner, above)) return false;
        // The marks turn with the submitted picture. The eyes and the counter stay put.
        if (!turn) return true;
        auto sent = card;
        sent.pose = core::Placed(*turn, card.pose);
        return Visible(sent, frame, corner, above);
    };
    using enum render::Interaction;
    const bool focused_time = quiet_focus && (guide == RoomMorning || guide == RoomNight);
    bool above = band || rows == Rows::AboveOnly;
    if (focused_time && !above) {
        // A mark already in the strip may light it on the next sample. Avoid jumping between rows on focus.
        const auto strip = core::SubtitleRect(marks.width, marks.height);
        const auto in_strip = [&](float at_x, float at_y) {
            const auto u = (.5f + at_x * away / marks.plane.width) * marks.width;
            const auto v = (.5f - at_y * away / marks.plane.height) * marks.height;
            return strip.left <= u && u < strip.left + strip.width && strip.top <= v && v < strip.top + strip.height;
        };
        above = in_strip(x, focus_y) || (other_time && in_strip((*other_time)[0], (*other_time)[1]));
    }
    if (above && focused_time) {
        const float height = (marks.plane.height + card.height) * .5f + .025f * away;
        card.pose.position = centre.position + core::Rotate(centre.orientation, {away * x, height, 0});
        if (visible(true)) return card;
        card = Plane(centre, away);
    }
    if (band || rows == Rows::AboveOnly) return {};
    if (visible(false)) return card;
    if (rows == Rows::Either) {
        card.pose.position = centre.position + core::Rotate(centre.orientation, {away * x, -away * y, 0});
        if (visible(false)) return card;
    }
    return {};
}

std::optional<RoomCaption> FindRoomCaption(const decima::RoomMarks& marks, const decima::ViewFrustum& lens) noexcept {
    using Word = decima::RoomWord;
    using enum render::Interaction;
    if (!marks.shown || marks.shown > marks.at.size() || !(lens.near_plane > 0) || lens.projection_mode != 0) return {};
    if (marks.focus && !std::has_single_bit(marks.focus)) return {};
    struct Spot {
        double x, y;
        bool focused;
        Word word;
    };
    std::array<Spot, 32> spots{};
    const auto nearby = [](double dx, double dy) { return std::abs(dx) <= .26 && std::abs(dy) >= .06 && std::abs(dy) <= .6; };
    std::size_t count = 0;
    std::optional<RoomCaption> choice;
    double first_y = 0;
    for (std::size_t i = 0; i < marks.shown; ++i) {
        const auto along = [&](const auto& axis) {
            double d = 0;
            for (std::size_t j = 0; j < 3; ++j) d += axis[j] * (marks.at[i].place[j] - lens.position[j]);
            return d;
        };
        const auto depth = along(lens.axis_forward);
        if (!std::isfinite(depth)) return {};
        const bool focus = (marks.focus & (1u << i)) != 0;
        const auto word = marks.words[i];
        // A low bed should be discoverable looking ahead. On the wall only echo what the game has in focus.
        const bool candidate = word != Word::None && (marks.focus ? focus : word != Word::Pack);
        if (candidate && (depth <= 0 || marks.at[i].action <= 0)) return {};
        if (depth <= 0) continue;
        const auto x = along(lens.axis_right) / depth, y = along(lens.axis_up) / depth;
        if (!std::isfinite(x) || !std::isfinite(y)) return {};
        spots[count++] = {x, y, focus, marks.at[i].action > 0 ? word : Word::None};
        if (!candidate) continue;
        if (std::abs(x) > .36 || y < -2 || y > .45) return {};
        if (!choice) {
            render::Interaction guide;
            switch (word) {
            case Word::Sleep: guide = RoomSleep; break;
            case Word::Pack: guide = RoomPack; break;
            case Word::SleepMorning: guide = RoomMorning; break;
            case Word::SleepNight: guide = RoomNight; break;
            default: return {};
            }
            choice = RoomCaption{guide, static_cast<float>(x), word == Word::Pack ? .22f : -.22f, 0};
            first_y = y;
            continue;
        }
        // With no focus, keep both times in the order of two distinct, nearby marks. Never choose one by proximity.
        const bool pair = (choice->guide == RoomMorning && word == Word::SleepNight) ||
                          (choice->guide == RoomNight && word == Word::SleepMorning);
        if (!pair || !nearby(x - choice->x, y - first_y)) return {};
        const bool morning_above = (word == Word::SleepMorning) == (y > first_y);
        choice->guide = morning_above ? RoomMorningNight : RoomNightMorning;
        choice->x = static_cast<float>((choice->x + x) * .5);
    }
    if (!choice) return {};
    const bool timed = choice->guide == RoomMorning || choice->guide == RoomNight;
    choice->quiet_focus = timed && marks.quiet && marks.focus && marks.named == marks.shown;
    if (choice->quiet_focus) {
        choice->focus_y = static_cast<float>(first_y);
        const auto other = choice->guide == RoomMorning ? Word::SleepNight : Word::SleepMorning;
        const Spot* second = nullptr;
        for (std::size_t i = 0; i < count; ++i) {
            if (spots[i].word != other) continue;
            if (second) {
                second = nullptr;  // ambiguous, wait for a real sample
                break;
            }
            second = &spots[i];
        }
        if (second && nearby(second->x - choice->x, second->y - first_y))
            choice->other_time = std::array{static_cast<float>(second->x), static_cast<float>(second->y)};
    }
    // A lost name must not turn an unfocused pair into an apparent single time.
    if (!marks.focus && timed && marks.named != marks.shown) return {};
    if (!(lens.left < lens.near_plane * (choice->x - RoomCaption::kWidth / 2) &&
          lens.right > lens.near_plane * (choice->x + RoomCaption::kWidth / 2))) return {};
    // Reserve the mark itself and extra room for the game's lettering on either side of each focused mark.
    const auto clear = [&](float row) {
        if (!(lens.bottom < lens.near_plane * (row - .05f) && lens.top > lens.near_plane * (row + .05f))) return false;
        for (std::size_t i = 0; i < count; ++i) {
            const auto& spot = spots[i];
            if (std::abs(spot.y - row) < (spot.focused ? .15 : .11) &&
                std::abs(spot.x - choice->x) < RoomCaption::kWidth / 2 + (spot.focused ? .40 : .07)) return false;
        }
        return true;
    };
    const bool first = clear(choice->y), second = clear(-choice->y);
    if (first && second) choice->rows = RoomCaption::Rows::Either;
    else if (second) choice->y = -choice->y;
    else if (!first && choice->quiet_focus) choice->rows = RoomCaption::Rows::AboveOnly;
    else if (!first) return {};
    return choice;
}

std::optional<RoomCaption> ReadRoomCaption(const decima::ViewFrustum& lens) noexcept {
    const auto place = RoomShown();
    const auto& tables = Tables();
    if (!place || !tables) return {};
    const auto marks = decima::ReadRoomOffers(*tables, *place, RoomTextTable());
    auto card = marks ? FindRoomCaption(*marks, lens) : std::nullopt;
    if (card) card->place = *place;
    return card;
}

void RoomCaptionShown(render::Interaction guide) noexcept {
    using enum render::Interaction;
    if (!render::IsRoomGuide(guide)) return;
    if (guide == RoomPack) {
        ++g_pack_frames;
        return;
    }
    ++g_sleep_frames;
    if (guide == RoomMorning) ++g_morning_frames;
    if (guide == RoomNight) ++g_night_frames;
    if (guide == RoomMorningNight || guide == RoomNightMorning) ++g_paired_frames;
}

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
    static RoomAction action;
    const auto view = LastForcedView(now);
    const auto& tables = Tables();
    const auto fields = wanted && room.there && tables ? decima::ReadRoomFields(*tables) : std::nullopt;
    const auto current = fields && room.free && !AnotherCamera() ? RoomShown() : std::nullopt;
    const auto* player = current ? PlayerEntity() : nullptr;
    const auto acting = action.Follow(fields, current, player, player ? decima::ReadEntityFrame(player) : std::nullopt, now);
    const auto place = fields ? fields->Place(acting) : std::nullopt;
    const auto marks = place && !acting ? decima::ReadRoomMarks(*tables) : std::nullopt;
    const auto hold = place && !acting ? decima::ReadRoomHold(*tables) : decima::RoomHold{};
    const bool shown = place && RoomShown() == place;
    const bool open = way.Follow({.wanted = wanted, .in_room = room.there, .free = room.free, .place = place, .shown = shown,
                                  .covered = view.forced && !view.room && shown,
                                  .marks = marks ? std::optional(marks->shown) : std::nullopt, .held = hold.held(),
                                  .acting = acting.has_value(), .now = now});
    decima::AllowRoomAction(open ? acting : std::nullopt);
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
    bool acting = false;
    auto room = stay.Look(drawing, clear, drawing && clear ? decima::RoomPlace(&acting) : std::nullopt, now);
    room.acting = acting && room.shown;
    return room;
}

void PublishRoom(std::optional<std::uint8_t> shown, bool acting) noexcept {
    g_shown = static_cast<std::uint16_t>(shown ? kThere | *shown | (acting ? kActing : 0) : 0);
    AskForRoom(shown && !acting);
    if (shown && acting) {
        RetireRoomPrompt();
        ++g_action_frames;
    }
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

bool RoomActing() noexcept { return (g_shown.load() & kActing) != 0; }

std::array<bool, 2> RoomHands(std::array<bool, 2> taken) noexcept {
    return RoomActing() || RoomShown() == decima::kPodPlace ? std::array{true, true} : taken;
}

bool RoomTurnsThing() noexcept { return RoomShown() == decima::kTurnPlace; }

std::string RoomReport(bool interface_shown, std::uint64_t frames) {
    const auto& tables = Tables();
    const auto place = tables ? decima::ReadRoomPlace(*tables) : std::nullopt;
    const auto marked = tables ? decima::ReadRoomMarks(*tables, place ? RoomTextTable() : 0) : std::nullopt;
    const auto marks = marked.value_or(decima::RoomMarks{});
    const auto fields = tables ? decima::ReadRoomFields(*tables) : std::nullopt;
    const auto hold = tables ? decima::ReadRoomHold(*tables) : decima::RoomHold{};
    std::string at = "[";
    std::uint32_t sleep = 0, pack = 0, morning = 0, night = 0;
    for (std::size_t i = 0; i < marks.shown; ++i) {
        const auto& [action, place_of] = marks.at[i];
        if (marks.words[i] == decima::RoomWord::Sleep) sleep |= 1u << i;
        if (marks.words[i] == decima::RoomWord::SleepMorning) morning |= 1u << i;
        if (marks.words[i] == decima::RoomWord::SleepNight) night |= 1u << i;
        if (marks.words[i] == decima::RoomWord::Pack) pack |= 1u << i;
        at += std::format("{}[{}, {:.3f}, {:.3f}, {:.3f}]", i ? ", " : "", action, place_of[0], place_of[1], place_of[2]);
    }
    sleep |= morning | night;
    const auto held = core::Json().Add("speech", hold.speech).Add("talk", hold.talk).Add("busy", hold.busy).Add("kept", hold.kept).Text();
    const auto raw = fields ? core::Json().Add("state", fields->state).Add("waiting", fields->waiting).Add("offers", fields->offers)
                                  .Add("first", fields->first).Add("chosen", fields->chosen).Text() : std::string("null");
    return core::Json().Add("known", tables.has_value()).Raw("place", place ? std::to_string(*place) : "null")
        .Add("shown", RoomShown().has_value()).Add("interface", interface_shown).Add("marks", marks.shown).Add("marks_read", marked.has_value())
        .Add("looked_at", marks.looked_at).Add("action", marks.action).Raw("marks_at", at + "]")
        .Add("named_marks", marks.named).Add("sleep_marks", std::popcount(sleep)).Add("pack_marks", std::popcount(pack))
        .Add("focus_mask", marks.focus).Add("sleep_mask", sleep).Add("pack_mask", pack)
        .Add("morning_mask", morning).Add("night_mask", night)
        .Add("sleep_frames", g_sleep_frames.load()).Add("pack_frames", g_pack_frames.load())
        .Add("morning_frames", g_morning_frames.load()).Add("night_frames", g_night_frames.load()).Add("paired_frames", g_paired_frames.load())
        .Add("frames", frames).Add("flat", RoomFlat()).Raw("fields", raw).Add("losses", g_losses.load()).Raw("hold", held)
        .Add("acting", RoomActing()).Add("action_frames", g_action_frames.load())
        .Raw("ring", RingReport()).Text();
}

}  // namespace ds2
