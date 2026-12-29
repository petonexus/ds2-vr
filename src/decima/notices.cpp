#include "decima/notices.h"

#include <windows.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr std::size_t kNotices = 0x10, kCall = 0x150;  // of the interface's table of controllers
constexpr std::size_t kLines = 0x30, kLine = 0x28, kTotal = 0xFD0, kScene = 0xFE8;  // of the controller of the notices
constexpr std::size_t kCalling = 0x38;                 // of the controller of the calls: one from its start to its end
constexpr std::size_t kSeconds = 0xD8;                 // of the game's clock, a double
constexpr std::uint32_t kThere = 1, kBegun = 2, kOver = 4;  // of a line's flags
constexpr std::uint8_t kScenes = 18;                   // EDSUIInfoLogHUDDisplayableState

using Lines = std::array<std::byte, core::NoticeList::kLines * kLine>;
static_assert(kLines + sizeof(Lines) == kTotal);

template <typename T>
T Field(const Lines& lines, std::size_t offset) noexcept {
    T result{};
    std::memcpy(&result, lines.data() + offset, sizeof result);
    return result;
}

bool Is(Address object, Address table) noexcept {
    Address found = 0;
    return object && ReadMemory(object, found) && found == table;
}

}  // namespace

std::optional<NoticeTables> ResolveNoticeTables() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    std::array<Address, 4> slots{};
    const auto has = [&](Address table, Address made, Address emptied) {
        return ReadMemory(base + table, slots) && slots[0] == base + made && slots[1] == base + emptied && slots[3] == base + 0x17A4130;
    };
    if (!base || !has(0x32E9A08, 0x1632A20, 0x16328F0) || !has(0x32D8DD8, 0x15AF2A0, 0x15AF310)) return {};
    return NoticeTables{base + 0xA1DED00, base + 0x623E338, base + 0x32E9A08, base + 0x32D8DD8};
}

std::optional<core::NoticeList> ReadNotices(const NoticeTables& tables) noexcept {
    Address parts = 0, clock = 0, notices = 0, call = 0;
    double seconds = 0;
    if (!ReadMemory(tables.parts, parts) || !parts || !ReadMemory(parts + kNotices, notices) || !Is(notices, tables.notices) ||
        !ReadMemory(tables.clock, clock) || !clock || !ReadMemory(clock + kSeconds, seconds) || !(seconds >= 0 && seconds < 1e9)) return {};

    // The game moves several lines to let one in, and counts it last. Its lock is left alone, so the same has to be seen twice.
    Lines lines, again;
    std::uint32_t total = 0, after = 0;
    std::uint8_t scene = 0;
    if (!ReadMemory(notices + kTotal, total) || !ReadMemory(notices + kLines, lines) || !ReadMemory(notices + kScene, scene) ||
        scene >= kScenes || !ReadMemory(notices + kLines, again) || !ReadMemory(notices + kTotal, after) || total != after || lines != again)
        return {};

    core::NoticeList list;
    list.total = total;
    list.now = static_cast<float>(seconds);  // rounded as the game rounds it for the lines
    for (std::size_t i = 0; i < list.lines.size(); ++i) {
        const auto at = i * kLine;
        const auto flags = Field<std::uint32_t>(lines, at + 0x1C), scenes = Field<std::uint32_t>(lines, at + 0x20);
        auto& line = list.lines[i];
        // The game's own test before it draws a line: not over yet, and allowed in the scene that runs, if one does.
        line.shows = (flags & kThere) && !(flags & kOver) && (!scene || scenes >> scene & 1);
        line.begun = flags & kBegun;
        line.order = Field<std::uint32_t>(lines, at + 0xC);
        line.due = Field<float>(lines, at + 0x14);
        line.urgency = Field<std::uint8_t>(lines, at + 0x10);
        line.icon = Field<std::uint8_t>(lines, at + 0x11);
        line.sound = Field<std::uint8_t>(lines, at + 0x12);
    }
    std::uint8_t calling = 0;
    list.calling = ReadMemory(parts + kCall, call) && Is(call, tables.call) && ReadMemory(call + kCalling, calling) && calling == 1;
    return list;
}

}  // namespace decima
