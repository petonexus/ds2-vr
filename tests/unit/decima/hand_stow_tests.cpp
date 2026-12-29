// Native requests can return true when the piece is going down. Verify the explicit destination and item.
#include "decima/hand_cargo.h"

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
void Check(bool yes, const char* why) {
    if (yes) return;
    std::fprintf(stderr, "hand stow: %s\n", why);
    std::exit(1);
}

constexpr std::uint64_t kId = (1ull << 62) + 17;
constexpr unsigned kStride = 0x1D0;
Address expected_piece{}, expected_pack{};
unsigned probes = 0, requests = 0;
std::uint8_t Fits(Address piece, Address destination) {
    ++probes;
    return piece == expected_piece && destination == expected_pack ? 0 : 1;
}
std::uint8_t Full(Address, Address) { return 4; }

struct Fixture {
    Block player = Block(0x57C0), parameters = Block(0x7080), controller = Block(0x7550), carrier = Block(0x60);
    Block carried = Block(0x60), slots = Block(kStride * 3), entries = Block(8), items = Block(8);
    Block entry = Block(0x118), piece = Block(0xA8), holding = Block(0x140);
    HandTables hands{100, 200, 300};
    explicit Fixture(int side) {
        expected_piece = At(piece);
        expected_pack = At(slots) + 2 * kStride;
        Put(player, 0x5658, At(controller));
        Put(player, 0x56C8, At(parameters));
        Put(player, 0x56D8, At(carrier));
        Put(controller, 0, hands.controller);
        Put(controller, 0x7548, 1);
        Put(parameters, 0, hands.parameters);
        Put(parameters, 0x5D0, 4u);
        Put(carrier, 0, hands.carrier);
        Put(carrier, 0x50, At(carried));
        Put(carried, 0x28, 3);
        Put(carried, 0x30, At(slots));
        Put(slots, 0, HandSlotKind(side));
        Put(slots, kStride, HandSlotKind(1-side));
        Put(slots, 2*kStride, kBackSlot);
        Put(slots, 0x10, 1);
        Put(slots, 0x18, At(entries));
        Put(slots, 0x20, std::uint16_t{4});
        Put(slots, 0x24, std::uint16_t{1});
        Put(entries, 0, At(entry));
        Put(entry, 0x108, 1);
        Put(entry, 0x110, At(items));
        Put(items, 0, At(piece));
        Put(piece, 0x98, At(slots));
        Put(piece, 0x18, kId);
        Put(holding, 0x28, At(player));
        Put(holding, 0x70, static_cast<unsigned char>(side));
        Put(holding, 0xD0, kId);
    }
    bool Can(int side, PieceFits* fits = Fits) const {
        return CanStowHeld(holding.data(), At(player), side, kId, hands, fits);
    }
};

bool Accept(void* holding, std::uint8_t slot) {
    ++requests;
    static_cast<unsigned char*>(holding)[0xCC] = 2;
    static_cast<unsigned char*>(holding)[0x138] = slot;
    return true;
}

bool Down(void* holding, std::uint8_t) {
    static_cast<unsigned char*>(holding)[0xCC] = 4;
    return true;
}

bool Ignore(void*, std::uint8_t) { return true; }
bool Elsewhere(void* holding, std::uint8_t) { return Accept(holding, 9); }

}  // namespace

int main() {
    for (int side : {0,1}) {
        Fixture f(side);
        probes = requests = 0;
        Check(f.Can(side) && probes == 1, "check that this one piece fits the actual backpack");
        Check(!f.Can(side, Full) && !f.Can(side, nullptr), "a full or unverified backpack cannot turn stow into put-down");
        Check(!f.Can(1-side) && !f.Can(3), "one hand cannot stow the other's piece");
        const auto reject = [side](auto change) {
            Fixture bad(side);
            change(bad);
            Check(!bad.Can(side), "an unsafe transfer never reaches the hand request");
        };
        reject([](Fixture& b) { Put(b.parameters, 0x5F4, 1u << 29); });  // NO_BACKPACK
        reject([](Fixture& b) { Put(b.parameters, 0x5D0, 0u); });
        reject([](Fixture& b) { Put(b.controller, 0x7548, 14); });
        reject([](Fixture& b) { Put(b.holding, 0x28, Address{}); });
        reject([](Fixture& b) { Put(b.holding, 0xCC, 2); });
        reject([](Fixture& b) { Put(b.holding, 0xCC, 4); });
        reject([](Fixture& b) { Put(b.holding, 0xD0, kId + 1); });
        reject([](Fixture& b) { Put(b.piece, 0x18, kId + 1); });
        reject([](Fixture& b) { Put(b.piece, 0x98, Address{}); });
        reject([](Fixture& b) { Put(b.slots, 0x24, std::uint16_t{2}); });
        reject([](Fixture& b) { Put(b.slots, 2*kStride, std::uint8_t{6}); });
        auto* holding = f.holding.data();
        Check(!QueueBackpack(holding, kId, nullptr), "no command without a verified helper");
        Check(!QueueBackpack(holding, kId+1, Accept) && !requests, "recheck the current ID at dispatch");
        Check(!QueueBackpack(holding, kId, Ignore), "a return code is not a queued transfer");
        Check(!QueueBackpack(holding, kId, Down), "a put-down flag is never a queued stow");
        Check(!QueueBackpack(holding, kId, Accept) && !requests, "a busy release is not replaced");
        Put(f.holding, 0xCC, 0);
        Check(!QueueBackpack(holding, kId, Elsewhere), "reject another destination");
        Put(f.holding, 0xCC, 0);
        requests = 0;
        Check(QueueBackpack(holding, kId, Accept) && requests == 1, "only an explicit backpack signal can be queued");
        Check(!QueueBackpack(holding, kId, Accept) && requests == 1, "the next callback cannot queue it again");
    }
    return 0;
}
