#include "decima/forced_interface.h"

#include <windows.h>

#include <array>
#include <bit>
#include <utility>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr unsigned kForced = 33, kFirst = 3, kLast = 58;  // EDSUISequence; 0 to 2 never decide
constexpr std::uint64_t kDeciding = ((1ull << (kLast + 1)) - 1) & ~((1ull << kFirst) - 1);
constexpr std::uint32_t kGone = 1, kHidden = 2;  // two ways that the game leaves a part out
constexpr std::size_t kCount = 0x10, kWords = 0x18;   // of a part's controller: a word for each piece of it
constexpr std::size_t kCompassMode = 0x28;            // 1 is the player's own first person
constexpr std::size_t kNoticeUp = 0xFEA;              // of the notices: 1 while their panel is up

bool Is(Address object, Address table) noexcept {
    Address found = 0;
    return object && ReadMemory(object, found) && found == table;
}

// The notices are not hidden but gone, by the forced view's own rule for them, and then their clock stands: those that come wait in
// line for as long as the first person lasts. Gives them back, or takes them out again as the game does (mode 1 of 0x145EAF0).
bool Notices(Address controller, bool there) noexcept {
    int count = 0;
    Address words = 0;
    std::uint32_t word = 0;
    if (!ReadMemory(controller + kCount, count) || count < 1 || count > 64 || !ReadMemory(controller + kWords, words) || !words ||
        words % alignof(std::uint32_t) || !ReadMemory(words, word)) return false;
    const auto wanted = there ? word & ~(kGone | kHidden) : (word | kGone) & ~kHidden;
    if (wanted != word) *reinterpret_cast<volatile std::uint32_t*>(words) = wanted;
    return true;
}

// Whether every piece is there. Changes `kHidden` of the ones that the game has not taken out otherwise.
bool Cover(Address controller, int pieces, bool hide) noexcept {
    int count = 0;
    Address words = 0;
    if (!ReadMemory(controller + kCount, count) || count < pieces || count > 64 || !ReadMemory(controller + kWords, words) ||
        !words || words % alignof(std::uint32_t)) return false;
    for (int i = 0; i < pieces; ++i) {
        const auto at = words + i * sizeof(std::uint32_t);
        std::uint32_t word = 0;
        if (!ReadMemory(at, word)) return false;
        const auto wanted = hide ? word | kHidden : word & ~kHidden;
        if (!(word & kGone) && wanted != word) *reinterpret_cast<volatile std::uint32_t*>(at) = wanted;
    }
    return true;
}

std::uint16_t Prompts(Address icons) noexcept {
    constexpr std::size_t kEntry = 0xB8;
    std::array<std::uint8_t, 7 * kEntry + 1> entries{};
    if (!ReadMemory(icons + 0xB4, entries)) return 0;
    std::uint16_t found = 0;
    for (std::size_t at = 0; at < entries.size(); at += kEntry) if (entries[at] == 1) ++found;
    return found;
}

bool ForcedDecides(std::uint64_t active) noexcept {
    active &= kDeciding;
    return active && std::countr_zero(active) == static_cast<int>(kForced);
}

// Whether the forced view decides, and what would decide without it is not one of `hide`, which leave the part out themselves.
bool OnlyForced(std::uint64_t active, std::uint64_t hide) noexcept {
    if (!ForcedDecides(active)) return false;
    active &= kDeciding;
    active &= active - 1;
    return !active || !(hide >> std::countr_zero(active) & 1);
}

}  // namespace

std::optional<ForcedTables> ResolveForcedTables() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    std::array<Address, 4> slots{};
    const auto has = [&](Address table, Address made, Address shown) {
        return ReadMemory(base + table, slots) && slots[0] == base + made && slots[3] == base + shown;
    };
    if (!base || !has(0x32DDD58, 0x15BA360, 0x15BA4C0) || !has(0x331C2C8, 0x17D26C0, 0x17D2860) ||
        !has(0x32F0090, 0x1648600, 0x17A4130) || !has(0x32E9D50, 0x163F020, 0x17A4130) || !has(0x32E9A08, 0x1632A20, 0x17A4130) ||
        !ReadMemory(base + 0x32B26B0, slots) || slots[0] != base + 0x145EC30 || slots[1] != base + 0x1469700) return {};
    return ForcedTables{base + 0x623EBF8, base + 0xA1DED00, base + 0x32B26B0, base + 0x32DDD58, base + 0x331C2C8, base + 0x32F0090,
                        base + 0x32E9D50, base + 0x32E9A08};
}

bool IsZoomPrompt(const void* request) noexcept {
    constexpr int kZoomIn = 214, kText = 0x75;  // the action (EDSFunction) and the words beside its button
    struct {
        int action, text;
    } asked{};
    return request && ReadMemory(reinterpret_cast<Address>(request) + 4, asked) && asked.action == kZoomIn && asked.text == kText;
}

bool ForcedCoversIcons(std::uint64_t active) noexcept {
    return OnlyForced(active, 1ull << 36 | 1ull << 39 | 1ull << 41 | 1ull << 42 | 1ull << 43 | 1ull << 45 | 1ull << 47);
}

// The compass that this turns on raises a sequence of its own while it opens and is open (37). It is not another's: taken for
// one, it closed the compass again in the next frame, over and over, and nothing of it was ever seen.
bool ForcedCoversMarks(std::uint64_t active) noexcept {
    return OnlyForced(active, 1ull << 36 | 1ull << 38 | 1ull << 39 | 1ull << 40 | 1ull << 41 | 1ull << 42 | 1ull << 43 |
                                  1ull << 45 | 1ull << 46 | 1ull << 51);
}

// 38 leaves them out only sometimes, and is taken as if it always did.
bool ForcedCoversNotices(std::uint64_t active) noexcept {
    return OnlyForced(active, 1ull << 36 | 1ull << 38 | 1ull << 39 | 1ull << 41 | 1ull << 42 | 1ull << 43 | 1ull << 45 | 1ull << 47);
}

ForcedView ForcedInterface::Follow(const ForcedTables& tables, bool icons, bool marks, bool notices, bool compass_too) noexcept {
    ForcedView view;
    Address screens = 0, parts = 0, sequence = 0, icon = 0, marker = 0, compass = 0;
    std::uint64_t active = 0;
    if (!ReadMemory(tables.screens, screens) || !screens || !ReadMemory(screens + 0x80, sequence) ||
        !Is(sequence, tables.sequence) || !ReadMemory(sequence + 0x10, active) ||
        !ReadMemory(tables.parts, parts) || !parts || !ReadMemory(parts + 0x18, icon) || !Is(icon, tables.icons) ||
        !ReadMemory(parts + 0x28, marker) || !Is(marker, tables.markers) ||
        !ReadMemory(parts + 0x40, compass) || !Is(compass, tables.compass)) return view;
    view.read = true;
    view.prompts = Prompts(icon);
    view.forced = active >> kForced & 1;
    if (!view.forced) {  // the game itself has set every part, for its own first person or the end of it
        lent_icons_ = lent_marks_ = lent_compass_ = lent_notices_ = false;
        return view;
    }
    const bool decides = ForcedDecides(active);
    if (icons && ForcedCoversIcons(active)) {
        view.icons = lent_icons_ = Cover(icon, 1, false);
    } else if (std::exchange(lent_icons_, false) && decides) {
        Cover(icon, 1, true);
    }

    if (Address log = 0; ReadMemory(parts + 0x10, log) && Is(log, tables.notices)) {
        if (notices && ForcedCoversNotices(active)) {
            std::uint8_t up = 0;
            lent_notices_ = Notices(log, true);
            view.notices = lent_notices_ && ReadMemory(log + kNoticeUp, up) && up;
        } else if (std::exchange(lent_notices_, false) && decides) {
            Notices(log, false);
        }
    }

    const auto mode = reinterpret_cast<volatile std::uint8_t*>(compass + kCompassMode);
    std::uint8_t now = 0;
    if (!ReadMemory(compass + kCompassMode, now)) return view;
    const bool covers = marks && ForcedCoversMarks(active) && now <= 1;
    if (covers) view.marks = lent_marks_ = Cover(marker, 3, false);
    else if (std::exchange(lent_marks_, false) && decides) Cover(marker, 3, true);
    if (covers && view.marks && compass_too) {
        view.marks = lent_compass_ = Cover(compass, 1, false);
        if (view.marks && !now) *mode = 1;
    } else if (std::exchange(lent_compass_, false)) {
        if (decides) Cover(compass, 1, true);
        if (now == 1) *mode = 0;
    }
    return view;
}

bool ForcedInterface::ShowRoom(const ForcedTables& tables, ApplySequences* apply, bool wanted) noexcept {
    Address screens = 0, parts = 0, sequence = 0, marks = 0, words = 0;
    std::uint64_t active = 0;
    if (!apply || !ReadMemory(tables.screens, screens) || !screens || !ReadMemory(screens + 0x80, sequence) ||
        !Is(sequence, tables.sequence) || sequence % alignof(std::uint64_t) || !ReadMemory(sequence + 0x10, active) ||
        !ReadMemory(tables.parts, parts) || !parts || !ReadMemory(parts + 0x20, marks) || !Is(marks, tables.room_marks) ||
        !ReadMemory(marks + kWords, words)) return lent_room_ = false;
    if (!wanted || !ForcedDecides(active)) {
        // Another sequence that decides has already put its own parts. Only the forced view does not put its own again by itself.
        if (std::exchange(lent_room_, false) && ForcedDecides(active)) apply(reinterpret_cast<void*>(sequence));
        return false;
    }
    const auto hidden = [&] {
        std::uint32_t word = 0;
        return ReadMemory(words, word) && (word & kHidden);
    };
    if (!lent_room_ || active != room_set_ || hidden() != room_hidden_) {
        auto& set = *reinterpret_cast<volatile std::uint64_t*>(sequence + 0x10);
        set = active & ~(1ull << kForced);
        apply(reinterpret_cast<void*>(sequence));
        set = set | 1ull << kForced;  // the game's module sets it again otherwise, and hides the parts in each frame
        lent_room_ = true;
        room_set_ = set;
        room_hidden_ = hidden();
    }
    return true;
}

}  // namespace decima
