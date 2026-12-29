// Whose hair of strands is left out of a frame. The numbers are places in the game's own memory (docs/hooks/1.10.89.0.md).
#include "decima/strand_hair.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

constexpr std::uintptr_t kTable = 0xA0B0;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "strand hair: %s\n", why);
    std::exit(1);
}

void Put(auto& block, std::size_t at, const auto& value) { std::memcpy(block.data() + at, &value, sizeof value); }

using Entity = std::array<std::byte, 0x100>;

struct Hair {
    std::vector<std::byte> holder = std::vector<std::byte>(0x11BC0);
    std::array<std::byte, 0x250> body{};

    explicit Hair(const Entity& entity) {
        Put(holder, 0, kTable);
        Put(holder, 0x28, body.data());
        Put(body, 0x78, entity.data());
        Put(holder, 0x40 + 0x114F8, std::uint8_t{1});
    }
    void* hair() { return holder.data() + 0x40; }
    bool Drawn() const { return holder[0x40 + 0x114F8] != std::byte{0}; }
    // One frame of it for that player: whether it was left out, which has to be what its own mark says.
    bool Leave(const Entity* player, std::uintptr_t table = kTable) {
        const auto before = holder;
        const bool left = decima::LeaveOutStrandHair(hair(), player ? player->data() : nullptr, table);
        Check(left != Drawn(), "the answer is what the hair has");
        if (!left) Check(holder == before, "hair that stays is not touched");
        return left;
    }
};

}  // namespace

int main() {
    Entity his{}, piece{}, another{}, below{};
    Put(piece, 0x80, his.data());
    Put(below, 0x80, another.data());
    Check(Hair(his).Leave(&his), "hair of his own entity goes");
    Check(Hair(piece).Leave(&his), "and that of a piece which hangs from him");
    Check(!Hair(another).Leave(&his) && !Hair(below).Leave(&his), "nobody else loses theirs");
    Check(!Hair(his).Leave(nullptr), "with nobody's head to leave out all of it stays");
    Check(!Hair(his).Leave(&his, 0) && !Hair(his).Leave(&his, kTable + 8), "nor is another kind of thing taken for hair");
    Hair gone(his);
    Put(gone.body, 0x78, std::uintptr_t{0});
    Check(!gone.Leave(&his), "hair without a body stays");
    Put(gone.holder, 0x28, std::uintptr_t{0});
    Check(!gone.Leave(&his), "or with nothing drawn of it");
    Check(!decima::StrandHairTable(nullptr) && !decima::StrandHairTable(his.data()), "at any other place than this build's there is no table");
}
