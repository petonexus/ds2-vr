#include "decima/private_room.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <string_view>

#include "decima/memory.h"
#include "decima/piece_facts.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr std::size_t kPlaceData = 0x226470;
struct Place {
    std::uint8_t state;
    std::array<std::byte, 0x87> bodies;
    std::int32_t offers, room_for;
    Address first;
    std::array<std::byte, 0x10> of_offers;
    Address chosen;
    std::uint8_t unknown, waiting;
    std::array<std::byte, 6> rest;
};
static_assert(offsetof(Place, offers) == 0x88 && offsetof(Place, chosen) == 0xA8 && offsetof(Place, waiting) == 0xB1 &&
              sizeof(Place) == 0xB8);

constexpr int kMarks = 32;
constexpr std::uint8_t kNoAction = 255;
std::atomic<std::uint8_t> g_action = kNoAction;
struct Mark {
    std::uint8_t style;
    std::array<std::byte, 3> gap;
    std::int32_t action;
    Address words;
    std::array<double, 3> place;
    std::array<std::byte, 8> more;
    std::uint8_t flags;
    std::array<std::byte, 7> rest;
};
static_assert(offsetof(Mark, words) == 8 && offsetof(Mark, place) == 0x10 && offsetof(Mark, flags) == 0x30 && sizeof(Mark) == 0x38);

// Several things have the same button. Treat the field before the position as a candidate only:
// ReadText requires the game's localized text table and a readable line. Never guess from EDSFunction.
RoomWord MarkWord(Address candidate, Address table, std::uint8_t& named) noexcept {
    std::array<char, 64> text{};
    ReadText(candidate, table, text);
    if (!text[0]) return RoomWord::None;
    ++named;
    for (auto& c : text) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    const std::string_view title(text.data());
    if (title == "sleep" || title == "dormir") return RoomWord::Sleep;
    if (title == "dormir até de manhã") return RoomWord::SleepMorning;
    if (title == "dormir até de noite") return RoomWord::SleepNight;
    if (title == "customize backpack" || title == "personalizar mochila" || title == "personalizar a mochila") return RoomWord::Pack;
    return RoomWord::None;
}

std::optional<Place> ReadPlace(const RoomTables& tables) noexcept {
    Address world = 0, data = 0, again = 0;
    Place place{};
    if (!ReadMemory(tables.data, world) || !world || !ReadMemory(world + kPlaceData, data) || !data || !ReadMemory(data, place) ||
        !ReadMemory(world + kPlaceData, again) || again != data) return {};  // the game frees one place before it makes the next
    return place;
}

// The part of the interface with the room's marks, or 0.
Address MarksPart(const RoomTables& tables) noexcept {
    Address parts = 0, controller = 0, table = 0;
    return ReadMemory(tables.parts, parts) && parts && ReadMemory(parts + 0x20, controller) && controller &&
           ReadMemory(controller, table) && table == tables.marks ? controller : 0;
}

}  // namespace

std::optional<RoomTables> ResolveRoomTables() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    std::array<Address, 4> slots{};
    // The room's own camera, and the part of the interface that draws its marks.
    if (!base || !ReadMemory(base + 0x3244D00, slots) || slots[3] != base + 0xE2F790 || !ReadMemory(base + 0x32E9D50, slots) ||
        slots[0] != base + 0x163F020 || slots[1] != base + 0x163F0A0 || slots[3] != base + 0x17A4130) return {};
    return RoomTables{base + 0x623E9C8, base + 0xA1DED00, base + 0x32E9D50, base + 0x623E690, base + 0x623E4A0};
}

std::optional<std::uint8_t> RoomFields::Place(std::optional<std::uint8_t> action) const noexcept {
    constexpr std::uint8_t kDance = 10, kTalk = 12, kLast = 15;
    if (waiting != 1 || (chosen && action != state) || offers < 1 || offers > kMarks || !first ||
        state > kLast || state == kDance || state == kTalk) return {};
    return state;
}

std::optional<std::uint8_t> ReadRoomPlace(const RoomTables& tables) noexcept {
    const auto fields = ReadRoomFields(tables);
    return fields ? fields->Place() : std::nullopt;
}

std::optional<RoomFields> ReadRoomFields(const RoomTables& tables) noexcept {
    const auto place = ReadPlace(tables);
    if (!place) return {};
    return RoomFields{place->state, place->waiting, place->offers, place->first != 0, place->chosen != 0};
}

void AllowRoomAction(std::optional<std::uint8_t> place) noexcept {
    g_action = place.value_or(kNoAction);
}

std::optional<std::uint8_t> RoomPlace(bool* acting) noexcept {
    static const auto tables = ResolveRoomTables();
    const auto fields = tables ? ReadRoomFields(*tables) : std::nullopt;
    const auto place = fields ? fields->Place(g_action.load()) : std::nullopt;
    if (acting) *acting = place && fields->chosen;
    return place;
}

std::optional<RoomMarks> ReadRoomMarks(const RoomTables& tables, Address text_table) noexcept {
    const auto controller = MarksPart(tables);
    std::array<Mark, kMarks> marks{};
    if (!controller || !ReadMemory(controller + 0x28, marks)) return {};
    RoomMarks found;
    for (const auto& mark : marks) {
        constexpr std::uint8_t kNone = 9, kShown = 1, kLookedAt = 4;
        if (mark.style >= kNone || !(mark.flags & kShown)) continue;
        found.at[found.shown] = {mark.action, mark.place};
        if (mark.flags & kLookedAt) found.focus |= 1u << found.shown;
        if (text_table && mark.words) found.words[found.shown] = MarkWord(mark.words, text_table, found.named);
        ++found.shown;
        if (mark.flags & kLookedAt && !found.looked_at++) found.action = mark.action;
    }
    return found;
}

std::optional<RoomMarks> ReadRoomOffers(const RoomTables& tables, std::uint8_t place, Address text_table) noexcept {
    if (!text_table || ReadRoomPlace(tables) != place) return {};
    const auto hold = ReadRoomHold(tables);
    if (hold.held() || hold.busy || hold.kept) return {};
    auto marks = ReadRoomMarks(tables, text_table);
    if (!marks || !marks->named || ReadRoomPlace(tables) != place) return {};
    marks->quiet = hold.quiet;
    return marks;
}

RoomHold ReadRoomHold(const RoomTables& tables) noexcept {
    RoomHold hold;
    Address speech = 0, talks = 0, list = 0, first = 0, talk = 0;
    const bool speaker_known = ReadMemory(tables.speech, speech) && (!speech || ReadMemory(speech + 0x50, hold.speech));
    if (!speaker_known) hold.speech = 0;
    std::uint8_t runs = 0;
    // An empty list is quiet. Losing the list during a read still leaves the game in charge of its own marks.
    const bool talk_known = [&] {
        if (!ReadMemory(tables.talks, talks)) return false;
        if (!talks) return true;
        if (!ReadMemory(talks, list)) return false;
        if (!list) return true;
        if (!ReadMemory(list + 0x30, first)) return false;
        if (!first) return true;
        if (!ReadMemory(first + 0x20, talk)) return false;
        return !talk || ReadMemory(talk + 0x10, runs);
    }();
    hold.talk = talk_known && runs == 1;
    std::array<std::uint8_t, 3> still{};
    const auto controller = MarksPart(tables);
    if (controller && ReadMemory(controller + 0x730, still)) {
        hold.busy = still[0] != 0;
        hold.kept = still[2] != 0;
        hold.quiet = speaker_known && !hold.speech && talk_known && !runs && !hold.busy && !hold.kept;
    }
    return hold;
}

std::optional<int> PromptAction(const void* request) noexcept {
    int action = 0;
    if (!request || !ReadMemory(reinterpret_cast<Address>(request) + 4, action)) return {};
    return action;
}

}  // namespace decima
