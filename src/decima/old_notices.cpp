#include "decima/old_notices.h"

#include <windows.h>

#include <array>
#include <cstddef>
#include <utility>

#include "decima/menu.h"

namespace decima {
namespace {

struct Notice {
    std::uint32_t unknown[3], number;
    std::uint8_t urgency, more[11];
    std::uint32_t flags, rest[2];
};
static_assert(sizeof(Notice) == 0x28 && offsetof(Notice, flags) == 0x1C);
constexpr std::uint32_t kThere = 1, kBegun = 2, kOver = 4, kTells = 8;  // of the flags
constexpr std::uint8_t kUrgent = 2;
constexpr std::size_t kFirst = 0x30, kMade = 0xFD0;  // in the object of the notices, which keeps a hundred: those, and the number of the next

template <class Value>
bool Read(std::uintptr_t address, Value& value) {
    return address > 0xffff && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address), &value, sizeof value, nullptr);
}

}  // namespace

int OldNotices::Follow(std::uintptr_t image) {
    std::uintptr_t states = 0, parts = 0, log = 0, table = 0;
    GameStates now;
    if (!Read(image + 0x623E4C0, states) || !Read(states + 0x160, now)) return 0;
    if (!now.Down()) return stood_ = true, before_ = 0;
    if ((!stood_ && !before_) || !Read(image + 0xA1DED00, parts) || !Read(parts + 0x10, log) || !Read(log, table) ||
        table != image + 0x32E9A08) return 0;
    auto* const lock = reinterpret_cast<SRWLOCK*>(log + 0xFD8);  // the game's own, for a new notice moves others along
    if (!TryAcquireSRWLockExclusive(lock)) return 0;             // next time
    int given_up = 0;
    std::array<Notice, 100> notices{};
    if (std::uint32_t made = 0; Read(log + kFirst, notices) && Read(log + kMade, made)) {
        if (stood_) before_ = made;
        const bool fell = std::exchange(stood_, false);
        bool left = false;
        for (std::size_t place = 0; place < notices.size(); ++place) {
            const auto& notice = notices[place];
            if (!(notice.flags & kThere) || notice.flags & kOver || notice.urgency == kUrgent || notice.number >= before_) continue;
            const bool tells = notice.flags & kTells, told = notice.flags & kBegun;
            left |= tells && !told;
            if (tells ? !told : !fell) continue;
            reinterpret_cast<Notice*>(log + kFirst)[place].flags |= kBegun | kOver;
            ++given_up;
        }
        if (!left) before_ = 0;
    }
    ReleaseSRWLockExclusive(lock);
    return given_up;
}

}  // namespace decima
