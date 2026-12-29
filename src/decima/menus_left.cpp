#include "decima/menus_left.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>

#include "decima/memory.h"

namespace decima {
namespace {

constexpr std::uint8_t kLoadingPage = 0xC;

template <class Value>
bool Read(std::uintptr_t address, Value& value) {
    return address > 0xffff && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address), &value, sizeof value, nullptr);
}

template <class Value>
Value ReadOr(std::uintptr_t address, Value otherwise = {}) {
    Value value{};
    return Read(address, value) ? value : otherwise;
}

// The controller of a page, in the table the root menu looks them up in: 24 bytes for each, the controller, the page's
// number at +8 and a hash at +0x10 that is zero when the place is free.
std::uintptr_t Controller(std::uintptr_t menus, std::uint8_t page) {
    const auto places = ReadOr<std::uintptr_t>(menus + 0x19C0);
    const auto size = ReadOr<std::int32_t>(menus + 0x19CC);
    if (!places || size <= 0 || size > 1024) return 0;
    struct Slot {
        std::uintptr_t owner;
        std::uint8_t id, unused[7];
        std::uint32_t hash;
    };
    static_assert(sizeof(Slot) == 0x18 && offsetof(Slot, hash) == 0x10);
    // One read for a typical table, rather than two per occupied slot on each menu poll.
    std::array<Slot, 128> slots{};
    const auto total = static_cast<std::size_t>(size);
    for (std::size_t first = 0; first < total; first += slots.size()) {
        const auto count = (std::min)(slots.size(), total - first);
        if (!ReadMemory(places + first * sizeof(Slot), slots.data(), count * sizeof(Slot))) return 0;
        for (std::size_t i = 0; i < count; ++i)
            if (slots[i].hash && slots[i].id == page) return slots[i].owner;
    }
    return 0;
}

std::uintptr_t Root(std::uintptr_t image, std::uintptr_t menus) {
    const auto root = ReadOr<std::uintptr_t>(menus + 0x19B8);
    return ReadOr<std::uintptr_t>(root) == image + 0x32C0D30 ? root : 0;
}

std::uintptr_t Menus(std::uintptr_t image) { return ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(image + 0x623EBF8)); }

// How far the way back to the body is, after a death, and the notices of the game that its last step waits for. A stage of
// 65535 is none.
std::string ReturnLeft(std::uintptr_t image) {
    const auto machine = ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(image + 0x623EB50) + 0x38) + 0x10);
    char text[80];
    std::string line = "; no return to the body";
    if (ReadOr<std::uintptr_t>(machine) == image + 0x32A4B20) {
        std::snprintf(text, sizeof text, "; return stage %u, phase %u", ReadOr<std::uint32_t>(machine + 0x58),
                      unsigned{ReadOr<std::uint8_t>(ReadOr<std::uintptr_t>(machine + 0x78) + 0xB4)});
        line = text;
    }
    struct Notice {
        std::uint32_t unknown[3], id, more[3], flags, rest[2];
    };
    static_assert(sizeof(Notice) == 0x28);
    std::array<Notice, 100> notices{};
    const auto log = ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(image + 0xA1DED00) + 0x10);
    if (ReadOr<std::uintptr_t>(log) != image + 0x32E9A08 || !Read(log + 0x30, notices)) return line + ", no notices";
    const auto made = ReadOr<std::uint32_t>(log + 0xFD0);
    const auto waiting = std::ranges::count_if(notices, [&](const Notice& notice) {  // a place that was never used has no number
        return notice.id % notices.size() == static_cast<std::size_t>(&notice - notices.data()) && notice.id < made &&
               made - notice.id <= 100 && !(notice.flags & 4);
    });
    std::snprintf(text, sizeof text, ", notices up %u, waiting %d", unsigned{ReadOr<std::uint8_t>(log + 0xFEA)}, static_cast<int>(waiting));
    return line + text;
}

}  // namespace

int RouteQuestion(std::uintptr_t menus, std::uintptr_t root) {
    const auto image = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (!menus || !root || Root(image, menus) != root) return -1;
    const auto owner = Controller(menus, 8);
    const auto table = image + 0x3307838;
    if (!owner || ReadOr<std::uintptr_t>(owner) != table) return -1;
    const auto tag = ReadOr<std::uint8_t>(owner + 0x41, 0xff);
    // The menu thread may replace a page without changing the stack. Ask the same owner twice.
    if (tag > 2 || Root(image, menus) != root || Controller(menus, 8) != owner ||
        ReadOr<std::uintptr_t>(owner) != table || ReadOr<std::uint8_t>(owner + 0x41, 0xff) != tag) return -1;
    return tag;
}

bool MenusDrawnAt(std::uintptr_t image) {
    const auto root = Root(image, Menus(image));
    return root && !ReadOr<std::uint8_t>(root + 0x18, 1) && !ReadOr<std::int32_t>(root + 0x50, 1) &&
           ReadOr<std::uintptr_t>(image + 0x62473F8);
}

std::string MenusLeftAt(std::uintptr_t image) {
    const auto menus = Menus(image), root = Root(image, menus);
    if (!root) return {};
    const auto byte = [](std::uintptr_t at) { return static_cast<unsigned>(ReadOr<std::uint8_t>(at)); };
    const auto states = ReadOr<std::uintptr_t>(image + 0x623E4C0), pictures = ReadOr<std::uintptr_t>(image + 0x62473F8);
    char text[400];
    std::snprintf(text, sizeof text, "root mode %u, pages %d, picture %s, quit %u/%u; menus drawn %d of %d; states %llX %llX",
                  byte(root + 0x18), ReadOr<std::int32_t>(root + 0x50), ReadOr<std::uintptr_t>(root + 0x10) ? "kept" : "none",
                  byte(root + 0x124), byte(root + 0x134), ReadOr<std::int32_t>(pictures + 0x7C, -1),
                  ReadOr<std::int32_t>(pictures + 0x88, -1), ReadOr<unsigned long long>(states + 0x160),
                  ReadOr<unsigned long long>(states + 0x168));
    std::string line = text;
    // What the root waits for, a menu that was asked for and has not opened, and what keeps the pictures alive.
    std::snprintf(text, sizeof text, "; busy %u/%u/%u, flags %X, fade %s, to open %d, to close %d, asked for %d/%u, pictures kept by %d/%u", byte(root + 0x136),
                  byte(root + 0x122), byte(root + 0x123), unsigned{ReadOr<std::uint16_t>(root + 0x64)},
                  ReadOr<float>(menus + 0x1A2C) <= ReadOr<float>(menus + 0x1A34) ? "over" : "runs", ReadOr<std::int32_t>(root + 0x7C), ReadOr<std::int32_t>(root + 0x88),
                  ReadOr<std::int32_t>(menus + 0x1990), byte(menus + 0x19A2), ReadOr<std::int32_t>(pictures + 0x78, -1),
                  byte(ReadOr<std::uintptr_t>(pictures + 0xC0) + 0x188));
    line += text;
    // Requests in line, and the state a quit lets pass first: both words are 0xFFFF while it rests.
    const auto subspace = ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(image + 0x623EB50) + 0x38) + 8);
    const bool known = ReadOr<std::uintptr_t>(subspace) == image + 0x32A6618;
    std::snprintf(text, sizeof text, "; in line %d, first kind %u, subspace %X/%X", ReadOr<std::int32_t>(root + 0x20),
                  byte(ReadOr<std::uintptr_t>(root + 0x28) + 0x22), known ? ReadOr<unsigned>(subspace + 0x50) : 0u,
                  known ? ReadOr<unsigned>(subspace + 0x58) : 0u);
    line += text + ReturnLeft(image);
    const auto page = Controller(menus, kLoadingPage);
    if (!page || ReadOr<std::uintptr_t>(page) != image + 0x32C1A18) return line + "; no loading page";
    std::snprintf(text, sizeof text, "; loading page open %u, close wanted %u, asked %u, kind %u, wait %u/%u/%u, streaming held %s",
                  byte(page + 0x18), byte(page + 0x28), byte(page + 0x29), byte(page + 0x30), byte(page + 0x45), byte(page + 0x4B),
                  byte(page + 0x4C), ReadOr<std::uint8_t>(ReadOr<std::uintptr_t>(image + 0x623FBC8) + 0x868B94, 1) ? "no" : "yes");
    return line + text;
}

std::string MenusLeft(const void* ui_load) {
    const auto image = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    return reinterpret_cast<std::uintptr_t>(ui_load) == image + 0x183077A ? MenusLeftAt(image) : std::string{};
}

bool MenusDrawn(const void* ui_load) {
    const auto image = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    return reinterpret_cast<std::uintptr_t>(ui_load) == image + 0x183077A && MenusDrawnAt(image);
}

}  // namespace decima
