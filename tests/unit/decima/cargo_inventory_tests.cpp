// Verify the actual owner and every 64-bit ID, not just the amount of space in use.
#include "decima/hand_cargo.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {
using namespace decima;
using Block = std::vector<unsigned char>;
using Address = std::uintptr_t;
Address At(const Block& b) { return reinterpret_cast<Address>(b.data()); }
void Put(Block& b, unsigned i, auto value) { std::memcpy(b.data() + i, &value, sizeof value); }
void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "inventory: %s\n", why);
    std::exit(1);
}
constexpr std::uint64_t kItem = (1ull << 62) + 42, kAnother = kItem + 1;
struct Pack {
    Block slot = Block(0x1D0), entry = Block(0x118), a = Block(0xA8), b = Block(0xA8);
    Block entries = Block(8), items = Block(16);
    Pack() {
        Put(slot, 0x10, 1);
        Put(slot, 0x18, At(entries));
        Put(slot, 0x20, std::uint16_t{8});
        Put(slot, 0x24, std::uint16_t{2});
        Put(entries, 0, At(entry));
        Put(entry, 0x108, 2);
        Put(entry, 0x110, At(items));
        Put(items, 0, At(a));
        Put(items, 8, At(b));
        Put(a, 0x18, kItem);
        Put(b, 0x18, kAnother);
        Put(a, 0x98, At(slot));
        Put(b, 0x98, At(slot));
    }
    auto Read() const { return ReadSlotPieces(At(slot)); }
};
}  // namespace

int main() {
    using namespace decima;
    Pack p;
    Check(SlotPieceCount(At(p.slot)) == 2 && SlotUnits(At(p.slot)) == 8, "two pieces can occupy eight units");
    const auto full = p.Read();
    Check(full && full->count == 2 && full->units == 8 && full->Has(kItem) && full->Has(kAnother) && !full->Has(42),
          "two distinct full-width IDs in one stack");
    const auto reject = [](auto damage) {
        Pack q;
        damage(q);
        Check(!q.Read(), "reject incomplete, duplicate, mixed-owner or unreadable slots");
    };
    reject([](Pack& q) { Put(q.b, 0x18, kItem); });
    reject([](Pack& q) { Put(q.b, 0x18, kNoPiece); });
    reject([](Pack& q) { Put(q.b, 0x98, At(q.a)); });
    reject([](Pack& q) { Put(q.slot, 0x24, std::uint16_t{1}); });
    reject([](Pack& q) { Put(q.slot, 0x24, std::uint16_t{65535}); });
    reject([](Pack& q) { Put(q.slot, 0x10, -1); });
    reject([](Pack& q) { Put(q.slot, 0x18, UINTPTR_MAX - 3); });
    reject([](Pack& q) { Put(q.entry, 0x108, -1); });
    reject([](Pack& q) { Put(q.items, 0, Address{}); });
    Check(!ReadSlotPieces(0) && !ReadSlotPieces(UINTPTR_MAX - 10), "invalid slot address");
    Put(p.slot, 0x10, 0);
    Put(p.slot, 0x24, std::uint16_t{0});
    Put(p.slot, 0x20, std::uint16_t{0});
    const auto empty = p.Read();
    Check(empty && !empty->count && !empty->Has(kItem), "known empty and unavailable are separate");
    CargoInventory moved{*empty, *full, *empty};
    Check(moved.Unique(), "two pieces can be in the same slot");
    moved.back = *full;
    Check(!moved.Unique(), "a transfer cannot report the same ID in hand and backpack");
    return 0;
}
