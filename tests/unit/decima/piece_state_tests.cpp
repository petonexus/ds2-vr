// Issue 141: what the mod reads of a piece in the air before a hand may have it.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "decima/hand_cargo.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "piece state: %s\n", why);
    std::exit(1);
}

struct Piece {
    alignas(16) std::array<std::byte, 0x140> bytes{};
    template <typename T>
    void Put(std::size_t offset, T value) { std::memcpy(bytes.data() + offset, &value, sizeof value); }
    std::uintptr_t at() const { return reinterpret_cast<std::uintptr_t>(bytes.data()); }
};

}  // namespace

int main() {
    constexpr std::uint64_t kId = 16923682974734257;
    Piece piece;
    piece.Put(0x18, kId);
    piece.Put(0x83, std::uint8_t{4});
    piece.Put(0xE8, std::uint32_t{0x08000001});
    piece.Put(0xEC, std::uint32_t{0x10000002});
    const auto loose = decima::ReadLooseState(piece.at(), kId);
    Check(loose && *loose == decima::LooseState{4, 0x08000001, 0x10000002, false} && loose->Takeable(), "a free piece, with both of its words");
    for (std::uint8_t state = 0; state < 6; ++state) {
        piece.Put(0x83, state);
        Check(decima::ReadLooseState(piece.at(), kId)->Takeable() == (state != 0 && state != 3), "0 and 3 are the states that no hand takes");
    }
    piece.Put(0x98, std::uintptr_t{0x1000});
    const auto held = decima::ReadLooseState(piece.at(), kId);
    Check(held && held->in_slot && !held->Takeable(), "nor is one that somebody has");
    Check(!decima::ReadLooseState(piece.at(), kId + 1), "another piece in the same place is not this one");
    piece.Put(0x18, decima::kNoPiece);
    Check(!decima::ReadLooseState(piece.at(), decima::kNoPiece) && !decima::ReadLooseState(0, kId), "and no piece has no state");
}
