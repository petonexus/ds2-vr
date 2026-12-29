// The flags of a rider, in made-up memory: the numbers are those of EDSPlayerActionFlagExported.
#include "decima/rider_flags.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

using Block = std::vector<unsigned char>;
std::uintptr_t At(const Block& b) { return reinterpret_cast<std::uintptr_t>(b.data()); }
void Put(Block& b, std::size_t at, auto value) { std::memcpy(b.data() + at, &value, sizeof value); }
void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "rider flags: %s\n", why);
    std::exit(1);
}

struct Rider {
    Block player = Block(0x5700), parameters = Block(0x700), controller = Block(16);
    Rider() {
        Put(player, 0x5658, At(controller));
        Put(player, 0x56C8, At(parameters));
        Put(parameters, 0x2B0, At(controller));
    }
    void Raise(unsigned flag) {
        const std::size_t at = 0x5D0 + flag / 32 * 4;
        std::uint32_t word = 0;
        std::memcpy(&word, parameters.data() + at, sizeof word);
        Put(parameters, at, word | 1u << flag % 32);
    }
    auto Read() const { return decima::ReadRiderFlags(player.data()); }
};

}  // namespace

int main() {
    Rider none;
    Check(none.Read() && !none.Read()->looking_around && !none.Read()->slow && !none.Read()->board_on_back, "none is up");
    Check(reinterpret_cast<std::uintptr_t>(none.Read()->word) == At(none.parameters) + 0x5D0, "the word that the gates ask");
    for (const unsigned flag : {2u, 75u, 318u}) {
        Rider rider;
        rider.Raise(flag);
        const auto read = rider.Read();
        Check(read && read->looking_around == (flag == 2) && read->slow == (flag == 75) && read->board_on_back == (flag == 318), "each flag alone");
    }
    Rider standing;
    standing.Raise(2), standing.Raise(75);
    {
        const decima::LookingAroundAside aside(standing.Read()->word);
        Check(!standing.Read()->looking_around && standing.Read()->slow, "aside, the first is down and the other one still up");
    }
    Check(standing.Read()->looking_around, "and it is back afterwards");
    Rider other;
    Put(other.parameters, 0x2B0, At(none.controller));
    Check(!other.Read(), "flags that belong to another controller are not his");
    Check(!decima::ReadRiderFlags(nullptr), "nobody rides");
    return 0;
}
