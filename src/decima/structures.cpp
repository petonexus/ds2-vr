#include "decima/structures.h"

#include <windows.h>

#include <algorithm>
#include <cmath>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr std::size_t kEntries = 0x8000;  // the index of a handle has fifteen bits (0xFCE874)
constexpr std::uint8_t kInvalid = 35;

}  // namespace

std::uintptr_t ResolveStructures() noexcept {
    // 0xFCE740 looks a ladder up: lea rdx, [rcx+0x5F0], then mov rcx, [list].
    constexpr std::array<std::uint8_t, 10> kLooksUp{0x48, 0x8D, 0x91, 0xF0, 0x05, 0x00, 0x00, 0x48, 0x8B, 0x0D};
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    std::array<std::uint8_t, 10> code{};
    std::int32_t to_list = 0;
    return ReadMemory(base + 0xFCE746, code) && code == kLooksUp && ReadMemory(base + 0xFCE750, to_list) ? base + 0xFCE754 + to_list : 0;
}

std::optional<Structures> ReadStructures(std::uintptr_t list, const std::array<double, 3>& from, double metres, std::size_t most) {
    Address manager = 0, entries = 0;
    if (!list || !ReadMemory(list, manager) || !manager || !ReadMemory(manager + 0x58, entries) || !entries) return {};
    Structures found;
    std::array<Address, 512> page;
    for (std::size_t at = 0; at < kEntries; at += page.size()) {
        if (!ReadMemory(entries + at * sizeof(Address), page)) break;  // how long the list is in memory is not known
        for (const auto thing : page) {
            if (!thing) continue;
            Structure one;
            if (!ReadMemory(thing + 0x28, one.category) || one.category >= kInvalid || !ReadMemory(thing + 0x70, one.number) ||
                !ReadMemory(thing + 0x10, one.place) || !std::ranges::all_of(one.place, [](double v) { return std::isfinite(v) && std::abs(v) < 1e6; })) {
                ++found.left_out;
                continue;
            }
            ++found.known;
            one.away = std::hypot(one.place[0] - from[0], one.place[1] - from[1], one.place[2] - from[2]);
            if (one.away <= metres) found.nearest.push_back(one);
        }
    }
    std::ranges::sort(found.nearest, {}, &Structure::away);
    if (found.nearest.size() > most) found.nearest.resize(most);
    return found;
}

}  // namespace decima
