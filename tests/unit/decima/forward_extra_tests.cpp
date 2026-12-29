// What the downscaled forward loop is given, read from a stand-in for the game's memory.
#include "decima/forward_extra.h"

#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "forward extra: %s\n", why);
    std::exit(1);
}

constexpr std::size_t kItem = 0x30;
using Item = std::array<std::byte, kItem>;
alignas(16) std::array<std::byte, 0x80> g_descriptors[6]{};
alignas(16) std::array<std::byte, 0x300> g_renderer{};
alignas(16) std::array<std::byte, 0x900> g_view{};

template <typename T>
void Put(std::byte* at, const T& value) {
    std::memcpy(at, &value, sizeof value);
}

// Descriptor n gets a technique mask with these bits (27, 29 and 30 are the three that matter).
void Mask(int n, std::initializer_list<int> bits) {
    std::uint64_t mask = 0;
    for (const int bit : bits) mask |= std::uint64_t{1} << bit;
    Put(g_descriptors[n].data() + 0x58, mask);
}

// An item whose tag points at descriptor n; `low` fills the four bits under the address that the game never reads as one.
Item ItemOf(int n, std::uint64_t low = 3) {
    Item item{};
    Put(item.data() + 8, reinterpret_cast<std::uintptr_t>(g_descriptors[n].data()) | low);
    return item;
}

constexpr std::int32_t kAll = INT32_MIN;  // as many as the list has

decima::ExtraForwardDraw Read(const std::vector<Item>& items, std::int32_t count = kAll) {
    return decima::ReadExtraForwardDraw(g_renderer.data(), g_view.data(), items.data(),
                                        count == kAll ? static_cast<std::int32_t>(items.size()) : count);
}

}  // namespace

int main() {
    using decima::Technique;
    constexpr auto bit = [](int n) { return std::uint64_t{1} << n; };
    Check(decima::TechniqueOf(bit(27)) == Technique::Half, "bit 27 is half");
    Check(decima::TechniqueOf(bit(30)) == Technique::Quarter, "bit 30 is quarter");
    Check(decima::TechniqueOf(bit(29)) == Technique::Extra, "bit 29 is extra");
    Check(decima::TechniqueOf(0) == Technique::None, "no bit is none");
    Check(decima::TechniqueOf(bit(24) | bit(26) | bit(28) | bit(31) | 0xFFFF) == Technique::None, "the other techniques are none");
    Check(decima::TechniqueOf(bit(27) | bit(29)) == Technique::Half, "27 wins over 29, as the loop tests it first");
    Check(decima::TechniqueOf(bit(30) | bit(29)) == Technique::Quarter, "30 wins over 29");
    Check(decima::TechniqueOf(bit(27) | bit(30)) == Technique::Half, "27 wins over 30");
    Check(decima::TechniqueOf(bit(27) | bit(30) | bit(29) | bit(24)) == Technique::Half, "27 wins over all");
    Check(decima::TechniqueOf(~std::uint64_t{0} & ~bit(27) & ~bit(30)) == Technique::Extra, "29 among every other bit is extra");

    Mask(0, {27});
    Mask(1, {29});
    Mask(2, {30});
    Mask(3, {24, 26});
    Mask(4, {27, 29});
    Mask(5, {29, 31});
    Put(g_renderer.data() + 0x2D8, std::uint32_t{960});
    Put(g_renderer.data() + 0x2DC, std::uint32_t{540});
    Put(g_view.data() + 0x89C, std::int32_t{1});

    auto draw = Read({ItemOf(0), ItemOf(1), ItemOf(2), ItemOf(3), ItemOf(1), ItemOf(4), ItemOf(5)});
    Check(draw.items == 7 && draw.half == 2 && draw.quarter == 1 && draw.extra == 3 && draw.unread == 0,
          "every item is counted once, by the first technique it has");
    Check(draw.view == 1 && draw.width == 960 && draw.height == 540, "the view's number and the extra target's size are read");

    draw = Read({ItemOf(1, 0), ItemOf(1, 0xF), ItemOf(1, 8)});
    Check(draw.extra == 3 && draw.unread == 0, "the four low bits of a tag are not part of the descriptor's address");

    draw = Read({ItemOf(3), ItemOf(3)});
    Check(draw.items == 2 && draw.half + draw.quarter + draw.extra == 0 && draw.unread == 0, "items of other techniques are items and nothing more");

    Item nowhere{};
    Put(nowhere.data() + 8, std::uintptr_t{0x10});
    draw = Read({ItemOf(1), nowhere, ItemOf(1)});
    Check(draw.items == 3 && draw.extra == 2 && draw.unread == 1, "an item whose descriptor cannot be read is unread, and the others still count");
    Put(nowhere.data() + 8, std::uintptr_t{0});
    draw = Read({nowhere});
    Check(draw.items == 1 && draw.unread == 1 && draw.extra == 0, "a tag of nothing is unread");

    draw = Read({});
    Check(draw.items == 0 && draw.unread == 0 && draw.width == 960, "no items, and the size is still read");
    Check(decima::ReadExtraForwardDraw(g_renderer.data(), g_view.data(), nullptr, 0).items == 0, "no list and no items");
    draw = Read({ItemOf(1), ItemOf(1)}, -4);
    Check(draw.items == 0 && draw.extra == 0 && draw.unread == 0, "a count under 1 is no items, as the loop sees it");
    draw = Read({ItemOf(1), ItemOf(1)}, 0);
    Check(draw.items == 0 && draw.extra == 0, "and so is zero");
    draw = Read({ItemOf(1), ItemOf(1), ItemOf(1)}, 2);
    Check(draw.items == 2 && draw.extra == 2, "only the first `count` items are read");

    draw = decima::ReadExtraForwardDraw(g_renderer.data(), g_view.data(), nullptr, 5);
    Check(draw.items == 5 && draw.unread == 5 && draw.extra == 0, "a list that is not there leaves every item unread");
    draw = decima::ReadExtraForwardDraw(g_renderer.data(), g_view.data(), reinterpret_cast<const void*>(0x10), 5);
    Check(draw.items == 5 && draw.unread == 5, "and so does one that cannot be read");

    // A list that runs into memory that is not there: the page after the second item is reserved, not committed.
    auto* pages = static_cast<std::byte*>(VirtualAlloc(nullptr, 2 * 4096, MEM_RESERVE, PAGE_NOACCESS));
    Check(pages && VirtualAlloc(pages, 4096, MEM_COMMIT, PAGE_READWRITE), "the test's own pages");
    const Item first = ItemOf(1);
    std::byte* end = pages + 4096 - 2 * kItem;
    std::memcpy(end, first.data(), kItem);
    std::memcpy(end + kItem, first.data(), kItem);
    draw = decima::ReadExtraForwardDraw(g_renderer.data(), g_view.data(), end, 2);
    Check(draw.items == 2 && draw.extra == 2, "a list that ends where memory ends is read whole");
    draw = decima::ReadExtraForwardDraw(g_renderer.data(), g_view.data(), end, 3);
    Check(draw.items == 3 && draw.unread == 3 && draw.extra == 0, "one that runs past it is unread, not guessed");
    VirtualFree(pages, 0, MEM_RELEASE);

    // More than the limit: read up to it and say how many are left.
    const std::size_t big = decima::kMaxItems + 10;
    auto* long_list = static_cast<std::byte*>(VirtualAlloc(nullptr, big * kItem, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    Check(long_list != nullptr, "the test's long list");
    const Item extra = ItemOf(1);
    for (std::size_t i = 0; i < big; ++i) std::memcpy(long_list + i * kItem, extra.data(), kItem);
    draw = decima::ReadExtraForwardDraw(g_renderer.data(), g_view.data(), long_list, static_cast<std::int32_t>(big));
    Check(draw.items == big && draw.extra == decima::kMaxItems && draw.unread == 10, "a long list is read up to the limit and the rest is unread");
    // The chunks that the list is read in must not drop or repeat an item: a different technique at each end, around the seams.
    const Item half = ItemOf(0);
    for (const std::size_t at : {std::size_t{0}, std::size_t{63}, std::size_t{64}, std::size_t{65}, std::size_t{127}, std::size_t{128},
                                 std::size_t{decima::kMaxItems - 1}})
        std::memcpy(long_list + at * kItem, half.data(), kItem);
    draw = decima::ReadExtraForwardDraw(g_renderer.data(), g_view.data(), long_list, static_cast<std::int32_t>(big));
    Check(draw.half == 7 && draw.extra == decima::kMaxItems - 7, "items at the seams of the chunks are each counted once");
    VirtualFree(long_list, 0, MEM_RELEASE);

    Put(g_renderer.data() + 0x2D8, std::uint32_t{0});
    Check(Read({ItemOf(1)}).width == 0, "a size of 0 is read as 0");
    Check(decima::ReadExtraForwardDraw(nullptr, g_view.data(), nullptr, 0).width == 0 &&
              decima::ReadExtraForwardDraw(reinterpret_cast<const void*>(0x10), g_view.data(), nullptr, 0).height == 0,
          "no renderer, or one that cannot be read, gives no size");
    Check(decima::ReadExtraForwardDraw(g_renderer.data(), nullptr, nullptr, 0).view == -1 &&
              decima::ReadExtraForwardDraw(g_renderer.data(), reinterpret_cast<const void*>(0x10), nullptr, 0).view == -1,
          "no view, or one that cannot be read, is view -1");
    Put(g_view.data() + 0x89C, std::int32_t{0});
    Check(Read({}).view == 0, "the first eye is view 0");
    std::puts("forward extra: all passed");
}
