// The game's list of structures in private memory: which stand near, and what is no structure.
#include "decima/structures.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace {

using Address = std::uintptr_t;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "structures: %s\n", why);
    std::exit(1);
}

struct Thing {
    alignas(8) std::array<std::byte, 0x80> bytes{};
    Thing(std::uint8_t category, std::uint32_t number, std::array<double, 3> place) {
        std::memcpy(bytes.data() + 0x28, &category, 1);
        std::memcpy(bytes.data() + 0x70, &number, 4);
        std::memcpy(bytes.data() + 0x10, &place, sizeof place);
    }
    Address at() const { return reinterpret_cast<Address>(bytes.data()); }
};

}  // namespace

int main() {
    const Thing tower(4, 11, {1010, 2000, 50}), rope(9, 12, {1000, 2004, 53}), far(9, 13, {9000, 2000, 50}), other(35, 14, {1000, 2000, 50}),
        lost(5, 15, {std::numeric_limits<double>::quiet_NaN(), 0, 0});
    std::vector<Address> entries(0x8000);
    entries[0] = tower.at(), entries[511] = rope.at(), entries[512] = far.at(), entries[0x7FFF] = other.at(), entries[7] = lost.at(), entries[8] = 8;
    std::array<Address, 16> manager{};
    manager[0x58 / 8] = reinterpret_cast<Address>(entries.data());
    Address list = reinterpret_cast<Address>(manager.data());
    const std::array<double, 3> here{1000, 2000, 50};
    const auto found = decima::ReadStructures(reinterpret_cast<Address>(&list), here, 300, 8);
    Check(found && found->known == 3 && found->left_out == 3, "all are counted, and what is no structure is left out");
    Check(found->nearest.size() == 2 && found->nearest[0].number == 12 && found->nearest[1].number == 11, "the nearest first, and none from far away");
    Check(found->nearest[0].category == 9 && std::abs(found->nearest[0].away - 5) < 1e-9, "with its kind and its distance");
    Check(decima::ReadStructures(reinterpret_cast<Address>(&list), here, 20000, 1)->nearest.size() == 1, "no more than asked for");
    list = 0;
    Check(!decima::ReadStructures(reinterpret_cast<Address>(&list), here, 300, 8) && !decima::ReadStructures(0, here, 300, 8), "before the game has a list");
    Check(!decima::ResolveStructures(), "another program has none");
    std::puts("structures: ok");
}
