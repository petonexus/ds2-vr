#include "decima/far_mark.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

#include "core/pose.h"
#include "decima/memory.h"
#include "decima/near_camera.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr std::size_t kPlayerPad = 0x56E0, kPlayerController = 0x5658;
constexpr std::size_t kUpdating = 0x2510E, kChosen = 0x25140, kChosenStride = 0xD8;  // of the pad: one record for each function
constexpr unsigned kMark = 169;
// The others that the game's profile puts on X in the world: the sensor's light, getting on and off, the way to the ship, use, act, step
// up, and rest. One that wants a hold does not mind the short press of a mark: each function counts the button for itself (0xEDFE10).
constexpr std::array<unsigned, 7> kOthers{163, 168, 173, 191, 192, 194, 198};
// Building angle and context-specific actions also bind X in the world when their page enables them.
constexpr std::array<unsigned, 6> kSpecial{204, 208, 209, 210, 211, 212};
constexpr float kLongHold = .3f;  // seconds, twice core::FarMark::kPress
constexpr std::array<unsigned, 3> kWords{0x2C, 0x2D, 0x150};  // a mark, one on what has a sign already, and with a mark in the world

constexpr std::size_t kMarks = 0xF4;                                              // of the first-person module
constexpr std::size_t kTurn = 0xFF0, kFound = 0x2113, kPlace = 0x2200;            // of the camera's mode
constexpr std::size_t kKeeper = 0x623E638, kKept = 0x7620;                        // a global, and its list: 100 marks
constexpr std::size_t kKeptPlace = 0x10, kKeptUsed = 0x30, kKeptStride = 0x70, kKeptCount = 100;

struct Chosen {
    unsigned words = 0;
    std::uint8_t page = 0;
    bool refused = false;
    bool waits = false;  // it takes a button that is held for longer than the mod's press
};
// What the pad has chosen for this function. Empty when it cannot be read; no words when nothing is offered.
std::optional<Chosen> ReadChosen(Address pad, unsigned function) noexcept {
    std::array<std::byte, 0x1C> record{};
    if (!ReadMemory(pad + kChosen + function * kChosenStride, record)) return {};
    Chosen chosen;
    unsigned named = 0;
    std::uint8_t refused = 0, hold = 0, tap = 0;
    float seconds = 0;
    std::memcpy(&chosen.page, record.data() + 1, sizeof chosen.page);
    std::memcpy(&named, record.data() + 4, sizeof named);
    std::memcpy(&chosen.words, record.data() + 8, sizeof chosen.words);
    std::memcpy(&hold, record.data() + 0x10, sizeof hold);
    std::memcpy(&refused, record.data() + 0x16, sizeof refused);
    std::memcpy(&tap, record.data() + 0x17, sizeof tap);
    std::memcpy(&seconds, record.data() + 0x18, sizeof seconds);
    chosen.refused = refused;
    chosen.waits = hold && !tap && seconds >= kLongHold;
    if (named != function) chosen.words = 0;
    return chosen;
}

Address Part(Address player, std::size_t offset, Address table) noexcept {
    Address part = 0, found = 0;
    return player && table && ReadMemory(player + offset, part) && part && ReadMemory(part, found) && found == table ? part : 0;
}

}  // namespace

std::optional<MarkReading> ReadMarkOffer(Address player, const RideTables& tables) noexcept {
    const auto pad = Part(player, kPlayerPad, tables.pad), controller = Part(player, kPlayerController, tables.controller);
    std::uint8_t updating = 0;
    if (!pad || !controller || !ReadMemory(pad + kUpdating, updating) || updating) return {};
    const auto mark = ReadChosen(pad, kMark);
    if (!mark) return {};
    MarkReading reading{core::MarkOffer::None, mark->words, 0, ButtonListed(controller, kMark, mark->page), mark->refused};
    for (const auto function : kOthers) {
        const auto other = ReadChosen(pad, function);
        if (!other) return {};
        if (other->words && other->page == mark->page && !other->waits) reading.other = function;
    }
    if (reading.listed && reading.words && !reading.other) {
        for (const auto function : kSpecial) {
            const auto other = ReadChosen(pad, function);
            if (!other) return {};
            if (other->words && other->page == mark->page && !other->refused && !other->waits &&
                ButtonListed(controller, function, other->page)) {
                reading.other = function;
                break;
            }
        }
    }
    if (!ReadMemory(pad + kUpdating, updating) || updating) return {};
    const bool marks = std::ranges::find(kWords, reading.words) != kWords.end();
    if (marks && reading.listed && !reading.other) reading.offer = reading.refused ? core::MarkOffer::Refused : core::MarkOffer::Ready;
    return reading;
}

bool OfferMark(void* module, Address first_person, const void* rider) noexcept {
    const auto at = reinterpret_cast<Address>(module);
    Address table = 0;
    const void* owner = nullptr;
    std::uint8_t marks = 1;
    if (!at || !first_person || !ReadMemory(at, table) || table != first_person) return false;
    if (rider && (!ReadMemory(at + 0x18, owner) || owner != rider)) return false;
    if (!ReadMemory(at + kMarks, marks) || marks) return false;
    *reinterpret_cast<volatile std::uint8_t*>(at + kMarks) = 1;
    return true;
}

bool IsLookPlace(const void* match) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<Address>(match) == base + 0xF27B30;
}

std::optional<LookTurn> TurnLook(void* mode, Address first_person, CameraLook look, const void* rider) noexcept {
    if (rider) {
        if (!PlayersOwnView(mode)) return {};
        if (!WheeledViewOf(mode, first_person, rider) && BoardViewOf(mode, first_person, rider) != BoardView::Riding &&
            !(ReadLook(mode, first_person) && PlayerOf(mode) == rider && RidesCarrier(rider))) return {};
    } else if (!ReadLook(mode, first_person)) return {};
    LookTurn turn;
    const auto& before = turn.before;
    if (!std::isfinite(look.pitch) || !std::isfinite(look.heading) ||
        !ReadMemory(reinterpret_cast<Address>(mode) + kTurn, turn.before)) return {};
    const float length = before[0] * before[0] + before[1] * before[1] + before[2] * before[2] + before[3] * before[3];
    if (!(std::abs(length - 1) < .002f)) return {};  // no turn, so not what this build keeps there
    // The game's axes: +Y ahead, +Z up. The heading grows to the left, as decima::CameraLook has it.
    const auto to = core::Multiply({0, 0, std::sin(look.heading / 2), std::cos(look.heading / 2)},
                                   {std::sin(look.pitch / 2), 0, 0, std::cos(look.pitch / 2)});
    const std::array<float, 4> turned{to.x, to.y, to.z, to.w};
    std::memcpy(static_cast<std::byte*>(mode) + kTurn, turned.data(), sizeof turned);
    return turn;
}

void PutLookBack(void* mode, const LookTurn& turn) noexcept {
    std::memcpy(static_cast<std::byte*>(mode) + kTurn, turn.before.data(), sizeof turn.before);
}

std::optional<LookedAt> ReadLookedAt(const void* mode) noexcept {
    const auto at = reinterpret_cast<Address>(mode);
    LookedAt looked;
    std::uint8_t found = 0;
    if (!at || !ReadMemory(at + kFound, found) || !ReadMemory(at + kPlace, looked.place) ||
        !std::ranges::all_of(looked.place, [](double axis) { return std::isfinite(axis); })) return {};
    looked.found = found;
    return looked;
}

namespace {

// An empty list is a valid baseline for a new mark. A failed read cannot establish one.
std::optional<std::size_t> ReadMarkList(Address keeper, std::span<std::array<float, 3>> places) noexcept {
    Address list = 0;
    std::array<std::byte, kKeptStride * kKeptCount> kept{};
    if (!keeper || !ReadMemory(keeper + kKept, list) || !list || !ReadMemory(list, kept)) return {};
    std::size_t count = 0;
    for (std::size_t mark = 0; mark < kKeptCount && count < places.size(); ++mark) {
        const auto* at = kept.data() + mark * kKeptStride;
        std::array<float, 3> stands{};
        std::memcpy(stands.data(), at + kKeptPlace, sizeof stands);
        if ((std::to_integer<unsigned>(at[kKeptUsed]) & 1) && std::ranges::all_of(stands, [](float axis) { return std::isfinite(axis); }))
            places[count++] = stands;
    }
    return count;
}

}  // namespace

std::size_t ReadMarkPlaces(Address keeper, std::span<std::array<float, 3>> places) noexcept {
    return ReadMarkList(keeper, places).value_or(0);
}

std::optional<Marks> ReadMarks(Address keeper, const std::array<double, 3>& place) noexcept {
    std::array<std::array<float, 3>, kKeptCount> places{};
    const auto count = ReadMarkList(keeper, places);
    if (!count) return {};
    Marks marks;
    marks.count = static_cast<unsigned>(*count);
    const auto apart = [&](const std::array<float, 3>& at) { return std::hypot(at[0] - place[0], at[1] - place[1], at[2] - place[2]); };
    if (marks.count) marks.nearest = *std::ranges::min_element(places.begin(), places.begin() + marks.count, {}, apart);
    return marks;
}

Address MarkKeeper() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    Address keeper = 0;
    return base && ReadMemory(base + kKeeper, keeper) ? keeper : 0;
}

}  // namespace decima
